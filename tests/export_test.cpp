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
  int width = 0;
  int height = 0;
  int rotation = 0;
};

Probe ProbeFile(const QString& path) {
  const QString entries = QStringLiteral(
      "format=duration:stream=index,codec_type,width,height:"
      "stream_side_data=rotation:stream_tags=rotate");
  QProcess p;
  p.start("ffprobe",
          {"-v", "error", "-show_entries", entries, "-of", "json", path});
  p.waitForFinished();
  const QJsonObject o =
      QJsonDocument::fromJson(p.readAllStandardOutput()).object();
  const QJsonArray streams = o["streams"].toArray();
  Probe out{.seconds = o["format"].toObject()["duration"].toString().toDouble(),
            .streams = streams.size()};
  for (const QJsonValue v : streams) {
    const QJsonObject s = v.toObject();
    if (s["codec_type"].toString() == "video") {
      out.width = s["width"].toInt();
      out.height = s["height"].toInt();
      out.rotation = -s["tags"].toObject()["rotate"].toString().toInt();
      for (const QJsonValue sd : s["side_data_list"].toArray()) {
        if (sd.toObject().contains("rotation")) {
          out.rotation = sd.toObject()["rotation"].toInt();
        }
      }
      break;
    }
  }
  return out;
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

  void detectsWorkingEncoders() {
    Exporter e;
    QTRY_VERIFY_WITH_TIMEOUT(e.encodersReady(), 15'000);
    const QVariantList list = e.encoders();
    QVERIFY(!list.isEmpty());
    QStringList names;
    for (const QVariant& item : list) {
      names.append(item.toMap()["name"].toString());
    }
    QVERIFY(names.contains("libx264"));
#ifdef __APPLE__
    QVERIFY(!names.contains("h264_nvenc"));
    QVERIFY(!names.contains("hevc_nvenc"));
    QVERIFY(!names.contains("av1_nvenc"));
    if (names.contains("h264_videotoolbox")) {
      Cut();
      QVERIFY(Run(e, "vt.mp4",
                  {{"lossless", false}, {"encoder", "h264_videotoolbox"}}));
      const Probe p = ProbeFile(dir_.filePath("vt.mp4"));
      QCOMPARE(p.streams, 3);
      QVERIFY2(qAbs(p.seconds - 5.5) < 0.2,
               qPrintable(QString::number(p.seconds)));
    }
#endif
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
                     {"burn", true},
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

  void keyframeStepJumpsBetweenKeyframes() {
    Exporter e;
    e.probe(source_);
    QTRY_VERIFY_WITH_TIMEOUT(e.keyframesReady(), 30'000);
    QVERIFY(e.keyframes().value(source_.toString()).toList().size() >= 10);
    QCOMPARE(e.stepKeyframe(source_, 0, 1), 1'000);
    QCOMPARE(e.stepKeyframe(source_, 1'000, 1), 2'000);
    QCOMPARE(e.stepKeyframe(source_, 2'000, -1), 1'000);
    QCOMPARE(e.stepKeyframe(source_, 1'000, -1), 0);
  }

  void separateClipsWritesOneFilePerClip() {
    Cut();
    Exporter e;
    QVERIFY(Run(e, "sep.mp4",
                {{"lossless", false}, {"separate", true}, {"srt", true}}));
    const Probe p1 = ProbeFile(dir_.filePath("sep-clip-01.mp4"));
    const Probe p2 = ProbeFile(dir_.filePath("sep-clip-02.mp4"));
    QCOMPARE(p1.streams, 3);
    QCOMPARE(p2.streams, 3);
    QVERIFY2(qAbs(p1.seconds - 3.0) < 0.1,
             qPrintable(QString::number(p1.seconds)));
    QVERIFY2(qAbs(p2.seconds - 2.5) < 0.1,
             qPrintable(QString::number(p2.seconds)));
    QVERIFY(Read("sep-clip-01.srt").contains("first"));
    QVERIFY(Read("sep-clip-02.srt")
                .contains("00:00:00,500 --> 00:00:01,500\nsecond"));
  }

  void audioTrackSelectionAndRotation() {
    Cut();
    Exporter e;
    e.probe(source_);
    QTRY_VERIFY_WITH_TIMEOUT(e.keyframesReady(), 30'000);

    // Lossless: keep track 1 only + 90 deg CW display rotation.
    QVERIFY(Run(e, "rot_ll.mp4",
                {{"lossless", true}, {"audioTrack", 1}, {"rotation", 90}}));
    const Probe ll = ProbeFile(dir_.filePath("rot_ll.mp4"));
    QCOMPARE(ll.streams, 2);
    QCOMPARE(ll.rotation, -90);

    // Lossless: strip audio completely.
    QVERIFY(Run(e, "muted_ll.mp4", {{"lossless", true}, {"audioTrack", -2}}));
    QCOMPARE(ProbeFile(dir_.filePath("muted_ll.mp4")).streams, 1);

    // Re-encode: keep track 0 only + 90 deg CW transpose (320x240 -> 240x320).
    QVERIFY(Run(e, "rot_re.mp4",
                {{"lossless", false}, {"audioTrack", 0}, {"rotation", 90}}));
    const Probe re = ProbeFile(dir_.filePath("rot_re.mp4"));
    QCOMPARE(re.streams, 2);
    QCOMPARE(re.width, 240);
    QCOMPARE(re.height, 320);
  }

  // A silent 4 s video of another shape, played first, then [0, 3s) of the
  // sample: letterboxed, with silence where it has no sound.
  void joinsVideos() {
    const QString other = dir_.filePath("other.mp4");
    QProcess ff;
    ff.start("ffmpeg", {"-v", "error", "-f", "lavfi", "-i",
                        "testsrc2=size=160x160:rate=30", "-t", "4", "-c:v",
                        "libx264", other});
    QVERIFY(ff.waitForFinished(60'000));
    QCOMPARE(ff.exitCode(), 0);
    timeline_.open(source_, 10'000, 2);
    QVERIFY(timeline_.split(3'000));
    QVERIFY(timeline_.remove(1));
    QCOMPARE(timeline_.addSource(QUrl::fromLocalFile(other), 4'000, 0, 0), 1);
    QVERIFY(timeline_.move(1, 0));
    Exporter e;
    e.probe(source_);
    e.probe(QUrl::fromLocalFile(other));
    QTRY_VERIFY_WITH_TIMEOUT(e.keyframesReady(), 30'000);
    QVERIFY(!e.canJoinLossless(&timeline_));
    QVERIFY(Run(e, "joined.mp4", {{"lossless", false}}));
    const Probe p = ProbeFile(dir_.filePath("joined.mp4"));
    QCOMPARE(p.streams, 3);
    QCOMPARE(p.width, 160);
    QCOMPARE(p.height, 160);
    QVERIFY2(qAbs(p.seconds - 7.0) < 0.2,
             qPrintable(QString::number(p.seconds)));
    QVERIFY(!Run(e, "joined_ll.mp4", {{"lossless", true}}));
  }

  void scaleQualityAndOverwriteOriginal() {
    Cut();
    Exporter e;
    QVERIFY(Run(e, "scaled.mkv",
                {{"lossless", false}, {"scaleHeight", 120}, {"quality", 1}}));
    const Probe sc = ProbeFile(dir_.filePath("scaled.mkv"));
    QCOMPARE(sc.width, 160);
    QCOMPARE(sc.height, 120);

    const QString target = dir_.filePath("overwrite_me.mp4");
    QVERIFY(QFile::copy(source_.toLocalFile(), target));
    const QUrl target_url = QUrl::fromLocalFile(target);
    QSignalSpy about(&e, &Exporter::aboutToOverwrite);
    QSignalSpy done(&e, &Exporter::finished);
    QVERIFY(e.start(
        target_url, target_url, &timeline_, nullptr,
        {{"lossless", false}, {"audioTracks", 2}, {"overwrite", true}}));
    QVERIFY(done.wait(60'000) && done.first().first().toBool());
    QCOMPARE(about.size(), 1);
    const Probe ow = ProbeFile(target);
    QVERIFY2(qAbs(ow.seconds - 5.5) < 0.1,
             qPrintable(QString::number(ow.seconds)));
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
    timeline_.open(source_, 10'000, 2);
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
    const bool ok = done.wait(60'000) && done.first().first().toBool();
    if (!ok) qWarning().noquote() << name << e.error();
    return ok;
  }
};

QTEST_GUILESS_MAIN(ExportTest)
#include "export_test.moc"
