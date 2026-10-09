// Runs real ffmpeg exports on a generated clip and checks the results.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "exporter.h"
#include "timeline.h"

namespace {

struct Probe {
  double seconds = 0;
  qsizetype streams = 0;
};

Probe ProbeFile(const QString& path) {
  QProcess p;
  p.start("ffprobe", {"-v", "error", "-show_entries",
                      "format=duration:stream=index", "-of", "json", path});
  p.waitForFinished();
  const QJsonObject o =
      QJsonDocument::fromJson(p.readAllStandardOutput()).object();
  return {.seconds = o["format"].toObject()["duration"].toString().toDouble(),
          .streams = o["streams"].toArray().size()};
}

}  // namespace

class ExportTest : public QObject {
  Q_OBJECT

 private slots:
  void initTestCase() {
    QVERIFY(dir_.isValid());
    const QString path = dir_.filePath("sample.mp4");
    QProcess ff;
    ff.start("ffmpeg", {"-v",   "error",
                        "-f",   "lavfi",
                        "-i",   "testsrc2=size=320x240:rate=30",
                        "-f",   "lavfi",
                        "-i",   "sine=frequency=440",
                        "-f",   "lavfi",
                        "-i",   "sine=frequency=880",
                        "-t",   "10",
                        "-map", "0",
                        "-map", "1",
                        "-map", "2",
                        "-c:v", "libx264",
                        "-g",   "30",
                        "-c:a", "aac",
                        path});
    QVERIFY(ff.waitForFinished(60'000));
    QCOMPARE(ff.exitCode(), 0);
    source_ = QUrl::fromLocalFile(path);
    captions_.Reset({{.start = 1'000, .end = 2'000, .text = "first"},
                     {.start = 6'000, .end = 7'000, .text = "second"}});
  }

  void lossless() {
    Cut();
    Exporter e;
    e.probe(source_);
    QTRY_VERIFY_WITH_TIMEOUT(e.keyframesReady(), 30'000);
    QCOMPARE(e.maxSnap(&timeline_), 500);  // 5.5s snaps to the 5s keyframe
    QVERIFY(Run(e, "lossless.mp4", {{"lossless", true}}));
    const Probe p = ProbeFile(dir_.filePath("lossless.mp4"));
    QCOMPARE(p.streams, 3);
    QVERIFY2(qAbs(p.seconds - 6.0) < 0.2,
             qPrintable(QString::number(p.seconds)));
  }

  void reencode() {
    Cut();
    Exporter e;
    QVERIFY(Run(e, "reencode.mp4", {{"lossless", false}}));
    const Probe p = ProbeFile(dir_.filePath("reencode.mp4"));
    QCOMPARE(p.streams, 3);
    QVERIFY2(qAbs(p.seconds - 5.5) < 0.1,
             qPrintable(QString::number(p.seconds)));
  }

  void cancelRemovesOutput() {
    Cut();
    Exporter e;
    QSignalSpy done(&e, &Exporter::finished);
    const QString out = dir_.filePath("canceled.mp4");
    QVERIFY(e.start(source_, QUrl::fromLocalFile(out), &timeline_, nullptr,
                    {{"lossless", false}, {"audioTracks", 2}}));
    e.cancel();
    QVERIFY(done.wait(30'000));
    QVERIFY(!done.first().first().toBool());
    QVERIFY(e.error().isEmpty());
    QVERIFY(!QFile::exists(out));
  }

  void rejectsSourceAsOutput() {
    Cut();
    Exporter e;
    QVERIFY(!e.start(source_, source_, &timeline_, nullptr, {}));
    QVERIFY(!e.error().isEmpty());
  }

  void losslessSoftTrackAndSidecars() {
    Cut();
    Exporter e;
    e.probe(source_);
    QTRY_VERIFY_WITH_TIMEOUT(e.keyframesReady(), 30'000);
    QVERIFY(Run(
        e, "soft.mp4",
        {{"lossless", true}, {"soft", true}, {"srt", true}, {"vtt", true}}));
    QCOMPARE(ProbeFile(dir_.filePath("soft.mp4")).streams, 4);
    // Lossless keeps [0,3s) and the snapped [5s,8s): 6s lands at 3s + 1s.
    QVERIFY(Read("soft.srt").contains("00:00:04,000 --> 00:00:05,000\nsecond"));
    QVERIFY(Read("soft.vtt").startsWith("WEBVTT"));
  }

  void reencodeBurnInAndSoftTrack() {
    Cut();
    Exporter e;
    QVERIFY(Run(
        e, "burn.mp4",
        {{"lossless", false}, {"burn", true}, {"soft", true}, {"srt", true}}));
    QCOMPARE(ProbeFile(dir_.filePath("burn.mp4")).streams, 4);
    // Exact cut keeps [0,3s) and [5.5s,8s): 6s lands at 3s + 0.5s.
    QVERIFY(Read("burn.srt").contains("00:00:03,500 --> 00:00:04,500\nsecond"));
  }

  void speakerNamesPrefixText() {
    Cut();
    CaptionList named;
    named.Reset({{.start = 1'000, .end = 2'000, .text = "first", .speaker = 1},
                 {.start = 6'000, .end = 7'000, .text = "second"}},
                1);
    named.renameSpeaker(1, "Jay");
    Exporter e;
    QSignalSpy done(&e, &Exporter::finished);
    QVERIFY(e.start(source_, QUrl::fromLocalFile(dir_.filePath("names.mp4")),
                    &timeline_, &named,
                    {{"lossless", false},
                     {"audioTracks", 2},
                     {"srt", true},
                     {"names", true}}));
    QVERIFY(done.wait(60'000) && done.first().first().toBool());
    QVERIFY(Read("names.srt").contains("Jay: first"));
    QVERIFY(Read("names.srt").contains("\nsecond"));  // no speaker, no prefix
  }

  void burnInNeedsReencode() {
    Cut();
    Exporter e;
    QVERIFY(!e.start(source_, QUrl::fromLocalFile(dir_.filePath("x.mp4")),
                     &timeline_, &captions_,
                     {{"lossless", true}, {"burn", true}}));
    QVERIFY(!e.error().isEmpty());
  }

  // Ends the slots section so moc won't run these as tests.
 private:  // NOLINT(readability-redundant-access-specifiers)
  QTemporaryDir dir_;
  QUrl source_;
  Timeline timeline_;
  CaptionList captions_;

  [[nodiscard]] QString Read(const QString& name) const {
    QFile f(dir_.filePath(name));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll())
                                       : QString();
  }

  // Keep [0, 3s) and [5.5s, 8s).
  void Cut() {
    timeline_.setDuration(0);
    timeline_.setDuration(10'000);
    QVERIFY(timeline_.split(3'000));
    QVERIFY(timeline_.split(5'500));
    QVERIFY(timeline_.trim(2, false, 8'000, true));
    QVERIFY(timeline_.remove(1));
  }

  bool Run(Exporter& e, const QString& name, QVariantMap options) {
    options.insert("audioTracks", 2);
    QSignalSpy done(&e, &Exporter::finished);
    if (!e.start(source_, QUrl::fromLocalFile(dir_.filePath(name)), &timeline_,
                 &captions_, options)) {
      return false;
    }
    return done.wait(60'000) && done.first().first().toBool();
  }
};

QTEST_GUILESS_MAIN(ExportTest)
#include "export_test.moc"
