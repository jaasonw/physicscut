// Runs every model in the models folder over a short speech clip.
#include <QCoreApplication>
#include <QSignalSpy>
#include <QTest>
#include <algorithm>

#include "transcriber.h"

class TranscribeTest : public QObject {
  Q_OBJECT

 private slots:
  void initTestCase() {
    // Keep the app's real settings out of reach.
    QCoreApplication::setOrganizationName("physicscut-test");
  }

  void eachModel_data() {
    QTest::addColumn<QString>("path");
    Transcriber t;
    t.setModelsDir(PHYSICSCUT_MODELS_DIR);
    if (t.models().isEmpty()) QSKIP("no models in " PHYSICSCUT_MODELS_DIR);
    for (const QVariant& m : t.models()) {
      const QVariantMap map = m.toMap();
      QTest::newRow(qPrintable(map["name"].toString()))
          << map["path"].toString();
    }
  }

  void eachModel() {
    QFETCH(QString, path);
    Transcriber t;
    t.setModelsDir(PHYSICSCUT_MODELS_DIR);
    QSignalSpy state(&t, &Transcriber::stateChanged);
    QVERIFY(t.start(QUrl::fromLocalFile(PHYSICSCUT_SPEECH), path, 0, 1, "en",
                    false));
    QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 120'000);
    QVERIFY2(t.error().isEmpty(), qPrintable(t.error()));

    const auto& caps = t.captions()->items();
    QVERIFY(!caps.empty());
    QString all;
    physicscut::Ms last = 0;
    for (const physicscut::Caption& c : caps) {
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
    t.setModelsDir(PHYSICSCUT_MODELS_DIR);
    if (t.models().isEmpty()) QSKIP("no models");
    t.captions()->Reset({{.start = 0, .end = 1'000, .text = "keep me"}});
    QVERIFY(t.start(QUrl::fromLocalFile(PHYSICSCUT_SPEECH),
                    t.models().first().toMap()["path"].toString(), 0, 1, "en",
                    false));
    t.cancel();
    QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 60'000);
    QVERIFY(t.error().isEmpty());
    QCOMPARE(t.captions()->count(), 1);
  }

  void speakersAreTold() {
    Transcriber t;
    t.setModelsDir(PHYSICSCUT_MODELS_DIR);
    if (!t.canDiarize()) QSKIP("no Sortformer model");
    const auto& models = t.models();
    const auto it = std::ranges::find_if(models, [](const QVariant& m) {
      return m.toMap()["engine"] == "Parakeet";
    });
    if (it == models.end()) QSKIP("no Parakeet model");
    // Stages stream from physicscut-stt as server-sent events.
    QStringList stages;
    connect(&t, &Transcriber::stateChanged, this, [&] {
      if (!stages.contains(t.status())) stages.append(t.status());
    });
    QVERIFY(t.start(QUrl::fromLocalFile(PHYSICSCUT_TWO_SPEAKERS),
                    it->toMap()["path"].toString(), 0, 1, "en", false, true));
    QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 120'000);
    QVERIFY2(t.error().isEmpty(), qPrintable(t.error()));
    QVERIFY2(
        stages.contains("Transcribing") && stages.contains("Finding speakers"),
        qPrintable(stages.join(", ")));
    QCOMPARE(t.captions()->speakers().size(), 2);
    // Voice A, then voice B ("... check the map."), then voice A again.
    const auto& caps = t.captions()->items();
    QCOMPARE(caps.front().speaker, 1);
    QCOMPARE(caps.back().speaker, 1);
    const auto map =
        std::ranges::find_if(caps, [](const physicscut::Caption& c) {
          return c.text.find("map") != std::string::npos;
        });
    QVERIFY(map != caps.end());
    QCOMPARE(map->speaker, 2);
  }

  void missingAudioIsAnError() {
    Transcriber t;
    t.setModelsDir(PHYSICSCUT_MODELS_DIR);
    if (t.models().isEmpty()) QSKIP("no models");
    QVERIFY(t.start(QUrl::fromLocalFile(PHYSICSCUT_SPEECH),
                    t.models().first().toMap()["path"].toString(), 5, 1, "en",
                    false));
    QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 60'000);
    QVERIFY(!t.error().isEmpty());
  }
};

QTEST_GUILESS_MAIN(TranscribeTest)
#include "transcribe_test.moc"
