// Runs every model in the models folder over a short speech clip.
#include <QCoreApplication>
#include <QSignalSpy>
#include <QTest>

#include "transcriber.h"

class TranscribeTest : public QObject {
  Q_OBJECT

 private slots:
  void initTestCase() {
    // Keep the app's real settings out of reach.
    QCoreApplication::setOrganizationName("pbsub-test");
  }

  void eachModel_data() {
    QTest::addColumn<QString>("path");
    Transcriber t;
    t.setModelsDir(PBSUB_MODELS_DIR);
    if (t.models().isEmpty()) QSKIP("no models in " PBSUB_MODELS_DIR);
    for (const QVariant& m : t.models()) {
      const QVariantMap map = m.toMap();
      QTest::newRow(qPrintable(map["name"].toString()))
          << map["path"].toString();
    }
  }

  void eachModel() {
    QFETCH(QString, path);
    Transcriber t;
    t.setModelsDir(PBSUB_MODELS_DIR);
    QSignalSpy state(&t, &Transcriber::stateChanged);
    QVERIFY(
        t.start(QUrl::fromLocalFile(PBSUB_SPEECH), path, 0, 1, "en", false));
    QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 120'000);
    QVERIFY2(t.error().isEmpty(), qPrintable(t.error()));

    const auto& caps = t.captions()->items();
    QVERIFY(!caps.empty());
    QString all;
    pbsub::Ms last = 0;
    for (const pbsub::Caption& c : caps) {
      QVERIFY(c.start >= last);
      QVERIFY(c.end > c.start);
      QVERIFY(c.end <= 7'000);
      last = c.start;
      all += QString::fromStdString(c.text) + ' ';
    }
    QVERIFY2(all.contains("video", Qt::CaseInsensitive), qPrintable(all));
    QVERIFY2(all.contains("caption", Qt::CaseInsensitive), qPrintable(all));
  }

  void cancelKeepsOldCaptions() {
    Transcriber t;
    t.setModelsDir(PBSUB_MODELS_DIR);
    if (t.models().isEmpty()) QSKIP("no models");
    t.captions()->Reset({{.start = 0, .end = 1'000, .text = "keep me"}});
    QVERIFY(t.start(QUrl::fromLocalFile(PBSUB_SPEECH),
                    t.models().first().toMap()["path"].toString(), 0, 1, "en",
                    false));
    t.cancel();
    QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 60'000);
    QVERIFY(t.error().isEmpty());
    QCOMPARE(t.captions()->count(), 1);
  }

  void missingAudioIsAnError() {
    Transcriber t;
    t.setModelsDir(PBSUB_MODELS_DIR);
    if (t.models().isEmpty()) QSKIP("no models");
    QVERIFY(t.start(QUrl::fromLocalFile(PBSUB_SPEECH),
                    t.models().first().toMap()["path"].toString(), 5, 1, "en",
                    false));
    QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 60'000);
    QVERIFY(!t.error().isEmpty());
  }
};

QTEST_GUILESS_MAIN(TranscribeTest)
#include "transcribe_test.moc"
