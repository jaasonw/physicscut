#include "remote_stt.h"

#include <QHash>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <algorithm>

#include "stt_api.h"

class RemoteSttTest : public QObject {
  Q_OBJECT

 private slots:
  void urlNormalization() {
    QCOMPARE(physicscut::TranscriptionsUrl("https://openrouter.ai/api/v1")
                 .toString(),
             QString("https://openrouter.ai/api/v1/audio/transcriptions"));
    QCOMPARE(physicscut::TranscriptionsUrl("https://api.openai.com/v1///")
                 .toString(),
             QString("https://api.openai.com/v1/audio/transcriptions"));
    QCOMPARE(physicscut::TranscriptionsUrl(
                 "https://openrouter.ai/api/v1/audio/transcriptions")
                 .toString(),
             QString("https://openrouter.ai/api/v1/audio/transcriptions"));
    QVERIFY(!physicscut::TranscriptionsUrl("   ").isValid());

    QCOMPARE(
        physicscut::ModelsUrl("https://openrouter.ai/api/v1").toString(),
        QString("https://openrouter.ai/api/v1/audio/transcriptions/models"));
    QCOMPARE(
        physicscut::ModelsUrl(
            "https://openrouter.ai/api/v1/audio/transcriptions")
            .toString(),
        QString("https://openrouter.ai/api/v1/audio/transcriptions/models"));
    QCOMPARE(physicscut::ModelsUrl("https://api.openai.com/v1").toString(),
             QString("https://api.openai.com/v1/models"));
  }

  void parsesRemoteModelLists() {
    const QByteArray or_body = R"({
      "data": [
        {
          "id": "openai/gpt-4o-transcribe",
          "name": "GPT-4o Transcribe",
          "output_modalities": [{
            "type": "transcription",
            "supported_parameters": {
              "response_format": {"values": ["json"]}
            }
          }]
        },
        {
          "id": "elevenlabs/scribe-v2",
          "name": "ElevenLabs: Scribe v2",
          "output_modalities": [{
            "type": "transcription",
            "supported_parameters": {
              "response_format": {"values": ["json", "verbose_json"]},
              "diarize": {"type": "boolean"}
            }
          }]
        }
      ]
    })";
    const auto or_models = physicscut::ParseRemoteModels(
        or_body,
        QUrl("https://openrouter.ai/api/v1/audio/transcriptions/models"));
    QCOMPARE(or_models.size(), std::size_t{2});
    QCOMPARE(or_models[0].id, QString("elevenlabs/scribe-v2"));
    QVERIFY(or_models[0].can_diarize);
    QVERIFY(or_models[0].verbose_json);
    QCOMPARE(or_models[1].id, QString("openai/gpt-4o-transcribe"));
    QVERIFY(!or_models[1].can_diarize);
    QVERIFY(!or_models[1].verbose_json);

    const QByteArray oa_body = R"({
      "data": [
        {"id": "gpt-4.1"},
        {"id": "whisper-1"},
        {"id": "gpt-4o-transcribe-diarize"}
      ]
    })";
    const auto oa_models = physicscut::ParseRemoteModels(
        oa_body, QUrl("https://api.openai.com/v1/models"));
    QCOMPARE(oa_models.size(), std::size_t{2});
    QCOMPARE(oa_models[0].id, QString("gpt-4o-transcribe-diarize"));
    QVERIFY(oa_models[0].can_diarize);
    QCOMPARE(oa_models[1].id, QString("whisper-1"));
    QVERIFY(!oa_models[1].can_diarize);
  }

  void apiKeyResolution() {
    const QUrl or_url("https://openrouter.ai/api/v1/audio/transcriptions");
    QCOMPARE(physicscut::ResolveApiKey("  sk-explicit  ", or_url),
             QString("sk-explicit"));
    QCOMPARE(physicscut::ResolveApiKey("Bearer sk-or-v1-abc", or_url),
             QString("sk-or-v1-abc"));
    QCOMPARE(physicscut::ResolveApiKey("OPENROUTER_API_KEY=\"sk-or-v1-abc\"",
                                       or_url),
             QString("sk-or-v1-abc"));
    qputenv("OPENROUTER_API_KEY", "sk-or-env");
    qputenv("OPENAI_API_KEY", "sk-oa-env");
    QCOMPARE(physicscut::ResolveApiKey("", or_url), QString("sk-or-env"));
    QCOMPARE(physicscut::ResolveApiKey(
                 "", QUrl("https://api.openai.com/v1/audio/transcriptions")),
             QString("sk-oa-env"));
    qunsetenv("OPENROUTER_API_KEY");
    qunsetenv("OPENAI_API_KEY");
  }

  void parsesWordTimestamps() {
    const QByteArray body = R"({
      "text": "Hello world.",
      "words": [
        {"word": "Hello", "start": 0.25, "end": 0.60},
        {"word": "world.", "start": 0.65, "end": 1.10}
      ],
      "usage": {"input_tokens": 120, "output_tokens": 30, "cost": 0.0004}
    })";
    QString err;
    const auto tx = physicscut::ParseOpenAiTranscript(body, 2'000, &err);
    if (!tx) QFAIL(qPrintable(err));
    QCOMPARE(tx->speakers, 0);
    QCOMPARE(tx->captions.size(), std::size_t{1});
    QCOMPARE(tx->captions[0].text, std::string("Hello world."));
    QCOMPARE(tx->captions[0].start, 250);
    QCOMPARE(tx->captions[0].end, 1'100);
    QCOMPARE(tx->usage.total_tokens, 150);
    QCOMPARE(physicscut::FormatUsage(tx->usage), QString("150 tok · $0.0004"));
  }

  void parsesDiarizedWords() {
    const QByteArray body = R"({
      "words": [
        {"word": "Hi", "start": 0.0, "end": 0.2, "speaker": "speaker_0"},
        {"word": "there", "start": 0.2, "end": 0.5, "speaker": "speaker_0"},
        {"word": "Hey", "start": 0.6, "end": 0.9, "speaker": "speaker_1"}
      ],
      "usage": {"seconds": 12.5, "cost": 0.025}
    })";
    QString err;
    const auto tx = physicscut::ParseOpenAiTranscript(body, 1'000, &err);
    if (!tx) QFAIL(qPrintable(err));
    QCOMPARE(tx->speakers, 2);
    QCOMPARE(tx->captions.size(), std::size_t{2});
    QCOMPARE(tx->captions[0].speaker, 1);
    QCOMPARE(tx->captions[1].speaker, 2);
    QCOMPARE(physicscut::FormatUsage(tx->usage), QString("12.5 s · $0.025"));
  }

  void parsesSpeakerSegments() {
    const QByteArray body = R"({
      "segments": [
        {"start": 0.0, "end": 1.5, "text": " First line ", "speaker": "A"},
        {"start": 1.6, "end": 3.0, "text": "Second line", "speaker": "B"}
      ]
    })";
    QString err;
    const auto tx = physicscut::ParseOpenAiTranscript(body, 3'000, &err);
    if (!tx) QFAIL(qPrintable(err));
    QCOMPARE(tx->speakers, 2);
    QCOMPARE(tx->captions.size(), std::size_t{2});
    QCOMPARE(tx->captions[0].speaker, 1);
    QCOMPARE(tx->captions[1].speaker, 2);
    QCOMPARE(tx->captions[0].text, std::string("First line"));
  }

  void fallsBackToPlainText() {
    const QByteArray body = R"({"text": "One two three", "duration": 3.0})";
    QString err;
    const auto tx = physicscut::ParseOpenAiTranscript(body, 0, &err);
    if (!tx) QFAIL(qPrintable(err));
    QCOMPARE(tx->captions.size(), std::size_t{1});
    QCOMPARE(tx->captions[0].text, std::string("One two three"));
    QCOMPARE(tx->captions[0].start, 0);
    QCOMPARE(tx->captions[0].end, 3'000);
  }

  void reportsApiErrors() {
    QString err;
    const auto tx = physicscut::ParseOpenAiTranscript(
        R"({"error": {"message": "Invalid API key"}})", 1'000, &err);
    QVERIFY(!tx.has_value());
    QCOMPARE(err, QString("Invalid API key"));
  }

  // The app writes uploads with QHttpMultiPart; physicscut-stt reads them with
  // ParseMultipart.
  void serverReadsAppMultipart() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    QByteArray received;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
      QTcpSocket* sock = server.nextPendingConnection();
      connect(sock, &QTcpSocket::readyRead, sock, [sock, &received] {
        received += sock->readAll();
        const qsizetype head = received.indexOf("\r\n\r\n");
        const QRegularExpressionMatch len =
            QRegularExpression("Content-Length: (\\d+)",
                               QRegularExpression::CaseInsensitiveOption)
                .match(QString::fromLatin1(
                    received.first(std::max<qsizetype>(head, 0))));
        if (head < 0 || !len.hasMatch() ||
            received.size() - head - 4 < len.captured(1).toLongLong()) {
          return;
        }
        sock->write(
            "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n"
            "Connection: close\r\n\r\n{}");
        sock->disconnectFromHost();
      });
    });
    QNetworkAccessManager net;
    QNetworkRequest req(
        QUrl(QString("http://127.0.0.1:%1/v1/audio/transcriptions")
                 .arg(server.serverPort())));
    // Audio bytes that look like a boundary must not end the part.
    const QByteArray audio("RIFF\r\n--x\r\n\0WAV", 15);
    QHttpMultiPart* mp = physicscut::BuildTranscriptionMultipart(
        audio, "audio.wav", "ggml-base.bin", "en", true, true, true, nullptr);
    QNetworkReply* reply = net.post(req, mp);
    mp->setParent(reply);
    QSignalSpy done(reply, &QNetworkReply::finished);
    QVERIFY(done.wait(5'000));
    reply->deleteLater();

    const qsizetype head = received.indexOf("\r\n\r\n");
    QVERIFY(head > 0);
    const QRegularExpressionMatch type =
        QRegularExpression("Content-Type: ([^\r]+)",
                           QRegularExpression::CaseInsensitiveOption)
            .match(QString::fromLatin1(received.first(head)));
    QVERIFY(type.hasMatch());
    const auto parts = physicscut::ParseMultipart(received.sliced(head + 4),
                                                  type.captured(1).toLatin1());
    if (!parts) QFAIL("no parts");
    QHash<QByteArray, physicscut::FormPart> by_name;
    for (const physicscut::FormPart& p : *parts) by_name.insert(p.name, p);
    QCOMPARE(by_name.value("file").body, audio);
    QCOMPARE(by_name.value("file").filename, QByteArray("audio.wav"));
    QCOMPARE(by_name.value("model").body, QByteArray("ggml-base.bin"));
    QCOMPARE(by_name.value("language").body, QByteArray("en"));
    QCOMPARE(by_name.value("response_format").body, QByteArray("verbose_json"));
    QCOMPARE(by_name.value("diarize").body, QByteArray("true"));
    QCOMPARE(by_name.value("stream").body, QByteArray("true"));
  }

  // physicscut-stt's verbose_json must come back as the captions it sent.
  void localTranscriptRoundTrips() {
    const std::vector<physicscut::Caption> captions{
        {.start = 0, .end = 1'500, .text = "Hello there.", .speaker = 1},
        {.start = 1'500, .end = 3'210, .text = "General Kenobi.", .speaker = 2},
        {.start = 4'000, .end = 4'500, .text = "Hm.", .speaker = 0},
        {.start = 4'500, .end = 5'001, .text = "Again.", .speaker = 1}};
    QString err;
    const auto tx = physicscut::ParseOpenAiTranscript(
        physicscut::TranscriptJson(captions, 5.1), 0, &err);
    if (!tx) QFAIL(qPrintable(err));
    QCOMPARE(tx->speakers, 2);
    QVERIFY(tx->captions == captions);
  }

  void sendsAuthorizationHeaderOnMultipartPost() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    QByteArray received;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
      QTcpSocket* sock = server.nextPendingConnection();
      connect(sock, &QTcpSocket::readyRead, sock, [sock, &received] {
        received += sock->readAll();
        if (received.contains("audio.mp3")) {
          sock->write(
              "HTTP/1.1 200 OK\r\n"
              "Content-Type: application/json\r\n"
              "Content-Length: 15\r\n"
              "Connection: close\r\n\r\n"
              "{\"text\":\"okay\"}");
          sock->disconnectFromHost();
        }
      });
    });

    QNetworkAccessManager net;
    QNetworkRequest req(
        QUrl(QString("http://127.0.0.1:%1/v1/audio/transcriptions")
                 .arg(server.serverPort())));
    req.setRawHeader("Authorization", "Bearer sk-or-v1-testtoken");
    QHttpMultiPart* mp = physicscut::BuildTranscriptionMultipart(
        "MP3DATA", "audio.mp3", "elevenlabs/scribe-v2", "en", true, true, false,
        nullptr);
    QNetworkReply* reply = net.post(req, mp);
    mp->setParent(reply);
    QSignalSpy done(reply, &QNetworkReply::finished);
    QVERIFY(done.wait(5'000));
    reply->deleteLater();

    QVERIFY2(received.contains("Authorization: Bearer sk-or-v1-testtoken\r\n"),
             received.constData());
    QVERIFY(received.contains("multipart/form-data"));
    QVERIFY(received.contains("name=\"diarize\""));
  }
};

QTEST_GUILESS_MAIN(RemoteSttTest)
#include "remote_stt_test.moc"
