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
  }

  void lossless() {
    Cut();
    Exporter e;
    e.probe(source_);
    QTRY_VERIFY_WITH_TIMEOUT(e.keyframesReady(), 30'000);
    QCOMPARE(e.maxSnap(&timeline_), 500);  // 5.5s snaps to the 5s keyframe
    QVERIFY(Run(e, "lossless.mp4", true));
    const Probe p = ProbeFile(dir_.filePath("lossless.mp4"));
    QCOMPARE(p.streams, 3);
    QVERIFY2(qAbs(p.seconds - 6.0) < 0.2,
             qPrintable(QString::number(p.seconds)));
  }

  void reencode() {
    Cut();
    Exporter e;
    QVERIFY(Run(e, "reencode.mp4", false));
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
    QVERIFY(e.start(source_, QUrl::fromLocalFile(out), &timeline_, false,
                    "libx264", 2));
    e.cancel();
    QVERIFY(done.wait(30'000));
    QVERIFY(!done.first().first().toBool());
    QVERIFY(e.error().isEmpty());
    QVERIFY(!QFile::exists(out));
  }

  void rejectsSourceAsOutput() {
    Cut();
    Exporter e;
    QVERIFY(!e.start(source_, source_, &timeline_, true, "libx264", 2));
    QVERIFY(!e.error().isEmpty());
  }

  // Ends the slots section so moc won't run these as tests.
 private:  // NOLINT(readability-redundant-access-specifiers)
  QTemporaryDir dir_;
  QUrl source_;
  Timeline timeline_;

  // Keep [0, 3s) and [5.5s, 8s).
  void Cut() {
    timeline_.setDuration(0);
    timeline_.setDuration(10'000);
    QVERIFY(timeline_.split(3'000));
    QVERIFY(timeline_.split(5'500));
    QVERIFY(timeline_.trim(2, false, 8'000, true));
    QVERIFY(timeline_.remove(1));
  }

  bool Run(Exporter& e, const QString& name, bool lossless) {
    QSignalSpy done(&e, &Exporter::finished);
    if (!e.start(source_, QUrl::fromLocalFile(dir_.filePath(name)), &timeline_,
                 lossless, "libx264", 2)) {
      return false;
    }
    return done.wait(60'000) && done.first().first().toBool();
  }
};

QTEST_GUILESS_MAIN(ExportTest)
#include "export_test.moc"
