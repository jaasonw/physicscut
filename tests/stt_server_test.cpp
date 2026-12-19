#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QtEndian>

#include "stt_api.h"
#include "tool_path.h"

namespace {

QByteArray Le16(quint16 v) {
  QByteArray b(2, '\0');
  qToLittleEndian(v, b.data());
  return b;
}

QByteArray Le32(quint32 v) {
  QByteArray b(4, '\0');
  qToLittleEndian(v, b.data());
  return b;
}

QByteArray MakePcm16Wav(int sample_count) {
  const QByteArray samples(static_cast<qsizetype>(sample_count) * 2, '\0');
  const QByteArray fmt =
      Le16(1) + Le16(1) + Le32(16000) + Le32(32000) + Le16(2) + Le16(16);
  return "RIFF" + Le32(static_cast<quint32>(36 + samples.size())) + "WAVE" +
         "fmt " + Le32(16) + fmt + "data" +
         Le32(static_cast<quint32>(samples.size())) + samples;
}

QByteArray MakeMultipart(const QByteArray& boundary, const QByteArray& model,
                         const QByteArray& filename, const QByteArray& file,
                         bool stream = false) {
  QByteArray body;
  body += "--" + boundary +
          "\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n" + model +
          "\r\n";
  if (stream) {
    body += "--" + boundary +
            "\r\nContent-Disposition: form-data; name=\"stream\"\r\n\r\n"
            "true\r\n";
  }
  body += "--" + boundary +
          "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"" +
          filename + "\"\r\nContent-Type: application/octet-stream\r\n\r\n" +
          file + "\r\n--" + boundary + "--\r\n";
  return body;
}

QByteArray ReadUntil(QTcpSocket& sock, const QByteArray& marker,
                     int timeout_ms = 5'000) {
  QByteArray buf;
  QElapsedTimer elapsed;
  elapsed.start();
  while (!buf.contains(marker) && elapsed.elapsed() < timeout_ms) {
    const int left = static_cast<int>(timeout_ms - elapsed.elapsed());
    if (left <= 0) break;
    if (sock.bytesAvailable() > 0 || sock.waitForReadyRead(left)) {
      buf += sock.readAll();
    } else if (sock.state() == QAbstractSocket::UnconnectedState) {
      buf += sock.readAll();
      break;
    }
  }
  return buf;
}

QByteArray PostMultipart(const QUrl& url, const QByteArray& boundary,
                         const QByteArray& body) {
  QTcpSocket sock;
  sock.connectToHost(url.host(), static_cast<quint16>(url.port()));
  if (!sock.waitForConnected(3'000)) return {};
  const QByteArray req =
      "POST /v1/audio/transcriptions HTTP/1.1\r\n"
      "Host: 127.0.0.1\r\n"
      "Content-Type: multipart/form-data; boundary=" +
      boundary + "\r\nContent-Length: " + QByteArray::number(body.size()) +
      "\r\nConnection: close\r\n\r\n" + body;
  sock.write(req);
  sock.flush();
  return ReadUntil(sock, "\r\n\r\n", 10'000);
}

struct ServerProc {
  QProcess proc;
  QByteArray line;
  QUrl url;

  ServerProc() = default;
  ServerProc(const ServerProc&) = delete;
  ServerProc& operator=(const ServerProc&) = delete;
  ServerProc(ServerProc&&) = delete;
  ServerProc& operator=(ServerProc&&) = delete;

  bool Start(const QStringList& args) {
    const QString exe = physicscut::FindTool("physicscut-stt");
    if (exe.isEmpty()) return false;
    QStringList all_args = args;
    all_args.append("--exit-with-stdin");
    proc.start(exe, all_args);
    if (!proc.waitForStarted(3'000)) return false;
    QElapsedTimer elapsed;
    elapsed.start();
    while (!proc.canReadLine() && elapsed.elapsed() < 5'000) {
      if (proc.state() == QProcess::NotRunning) break;
      proc.waitForReadyRead(100);
    }
    if (!proc.canReadLine()) return false;
    line = proc.readLine().trimmed();
    if (!line.startsWith("listening ")) return false;
    url = QUrl(QString::fromUtf8(line.sliced(10)));
    return url.isValid();
  }

  ~ServerProc() {
    if (proc.state() == QProcess::NotRunning) return;
    proc.closeWriteChannel();
    if (!proc.waitForFinished(3'000)) {
      proc.kill();
      proc.waitForFinished();
    }
  }
};

}  // namespace

class SttServerTest : public QObject {
  Q_OBJECT

 private slots:
  void rejectsBadKeyBeforeBody() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ServerProc srv;
    QVERIFY(srv.Start({"--models-dir", dir.path(), "--api-key", "secret"}));

    QTcpSocket sock;
    sock.connectToHost(srv.url.host(), static_cast<quint16>(srv.url.port()));
    QVERIFY(sock.waitForConnected(3'000));
    sock.write(
        "POST /v1/audio/transcriptions HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Authorization: Bearer wrong\r\n"
        "Content-Type: multipart/form-data; boundary=b\r\n"
        "Content-Length: 1048576\r\n"
        "\r\n");
    sock.flush();

    const QByteArray resp = ReadUntil(sock, "\r\n");
    QVERIFY2(resp.startsWith("HTTP/1.1 401"), resp.constData());
  }

  void rejectsOversizedHeadersWithTerminator() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ServerProc srv;
    QVERIFY(srv.Start({"--models-dir", dir.path()}));

    QTcpSocket sock;
    sock.connectToHost(srv.url.host(), static_cast<quint16>(srv.url.port()));
    QVERIFY(sock.waitForConnected(3'000));
    const QByteArray big_header =
        "GET /v1/models HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "X-Pad: " +
        QByteArray(static_cast<qsizetype>(66) * 1024, 'a') + "\r\n\r\n";
    sock.write(big_header);
    sock.flush();

    const QByteArray resp = ReadUntil(sock, "\r\n");
    QVERIFY2(resp.startsWith("HTTP/1.1 400"), resp.constData());
  }

  void expiresIncompleteRequest() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ServerProc srv;
    QVERIFY(
        srv.Start({"--models-dir", dir.path(), "--request-timeout-ms", "150"}));

    QTcpSocket sock;
    sock.connectToHost(srv.url.host(), static_cast<quint16>(srv.url.port()));
    QVERIFY(sock.waitForConnected(3'000));
    sock.write(
        "POST /v1/audio/transcriptions HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Content-Type: multipart/form-data; boundary=b\r\n"
        "Content-Length: 100\r\n"
        "\r\n");
    sock.flush();

    const QByteArray resp = ReadUntil(sock, "\r\n", 3'000);
    QVERIFY2(resp.startsWith("HTTP/1.1 408"), resp.constData());
  }

  void rejectsOverLimitDecode() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile model(dir.filePath("ggml-tiny.bin"));
    QVERIFY(model.open(QIODevice::WriteOnly));
    model.close();

    ServerProc srv;
    QVERIFY(
        srv.Start({"--models-dir", dir.path(), "--max-decoded-bytes", "1024"}));

    const QByteArray boundary = "physicscut-limit";
    QFile speech(PHYSICSCUT_SPEECH);
    QVERIFY(speech.open(QIODevice::ReadOnly));
    const QByteArray opus_resp =
        PostMultipart(srv.url, boundary,
                      MakeMultipart(boundary, "ggml-tiny.bin", "speech.opus",
                                    speech.readAll()));
    QVERIFY2(opus_resp.startsWith("HTTP/1.1 413"), opus_resp.constData());

    const QByteArray wav_resp =
        PostMultipart(srv.url, boundary,
                      MakeMultipart(boundary, "ggml-tiny.bin", "audio.wav",
                                    MakePcm16Wav(300)));
    QVERIFY2(wav_resp.startsWith("HTTP/1.1 413"), wav_resp.constData());
  }

  void rejectsOverlappingRequestWhenBusy() {
    const physicscut::ModelFiles files =
        physicscut::ScanModels(PHYSICSCUT_MODELS_DIR);
    if (files.speech.empty()) QSKIP("no models");

    ServerProc srv;
    QVERIFY(srv.Start({"--models-dir", PHYSICSCUT_MODELS_DIR}));

    QFile speech(PHYSICSCUT_SPEECH);
    QVERIFY(speech.open(QIODevice::ReadOnly));
    const QByteArray boundary = "physicscut-busy";
    const QByteArray body =
        MakeMultipart(boundary, files.speech.front().fileName().toUtf8(),
                      "speech.opus", speech.readAll(), true);

    QTcpSocket s1;
    QTcpSocket s2;
    s1.connectToHost(srv.url.host(), static_cast<quint16>(srv.url.port()));
    s2.connectToHost(srv.url.host(), static_cast<quint16>(srv.url.port()));
    QVERIFY(s1.waitForConnected(3'000));
    QVERIFY(s2.waitForConnected(3'000));

    s1.write(
        "POST /v1/audio/transcriptions HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Content-Type: multipart/form-data; boundary=" +
        boundary + "\r\nContent-Length: " + QByteArray::number(body.size()) +
        "\r\nConnection: close\r\n\r\n" + body);
    s1.flush();

    const QByteArray r1 = ReadUntil(s1, "HTTP/1.1 200 OK");
    QVERIFY2(r1.startsWith("HTTP/1.1 200 OK"), r1.constData());

    s2.write(
        "POST /v1/audio/transcriptions HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Content-Type: multipart/form-data; boundary=b\r\n"
        "Content-Length: 1024\r\n"
        "\r\n");
    s2.flush();

    const QByteArray r2 = ReadUntil(s2, "\r\n");
    QVERIFY2(r2.startsWith("HTTP/1.1 503"), r2.constData());
    s1.disconnectFromHost();
  }

  void formatsIpv6ListeningUrl() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ServerProc srv;
    if (!srv.Start({"--models-dir", dir.path(), "--host", "::1"})) {
      if (srv.proc.state() == QProcess::NotRunning &&
          srv.proc.exitStatus() == QProcess::NormalExit &&
          srv.proc.exitCode() == 1) {
        QSKIP("IPv6 loopback unavailable");
      }
      QFAIL("physicscut-stt failed to listen on ::1");
    }
    QVERIFY2(srv.line.startsWith("listening http://[::1]:"),
             srv.line.constData());
    QCOMPARE(srv.url.host(), QString("::1"));
    QVERIFY(srv.url.port() > 0);
  }
};

QTEST_GUILESS_MAIN(SttServerTest)
#include "stt_server_test.moc"
