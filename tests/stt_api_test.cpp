#include "stt_api.h"

#include <QTest>
#include <QtEndian>
#include <cstring>

namespace {

QByteArray Le32(quint32 v) {
  QByteArray b(4, '\0');
  qToLittleEndian(v, b.data());
  return b;
}

QByteArray Le16(quint16 v) {
  QByteArray b(2, '\0');
  qToLittleEndian(v, b.data());
  return b;
}

// data_size overrides the data chunk's size field (ffmpeg writes 0xFFFFFFFF
// or 0 when streaming to a pipe).
QByteArray Wav(quint16 format, quint16 bits, quint32 rate,
               const QByteArray& samples, quint32 data_size) {
  QByteArray fmt = Le16(format) + Le16(1) + Le32(rate) + Le32(rate * bits / 8) +
                   Le16(bits / 8) + Le16(bits);
  return "RIFF" + Le32(0) + "WAVE" + "LIST" + Le32(3) + "abc" + '\0' + "fmt " +
         Le32(16) + fmt + "data" + Le32(data_size) + samples;
}

}  // namespace

class SttApiTest : public QObject {
  Q_OBJECT

 private slots:
  void readsPcm16Wav() {
    const QByteArray samples = Le16(0) + Le16(16384) + Le16(0x8000);
    const auto pcm = physicscut::ParseWav16kMono(
        Wav(1, 16, 16000, samples, static_cast<quint32>(samples.size())));
    if (!pcm) QFAIL("no pcm");
    QCOMPARE(pcm->size(), std::size_t{3});
    QCOMPARE(pcm->at(1), 0.5F);
    QCOMPARE(pcm->at(2), -1.0F);
  }

  void readsStreamedWavWithUnknownSize() {
    const QByteArray samples = Le16(100) + Le16(200);
    for (const quint32 size : {0xFFFFFFFFU, 0U}) {
      const auto pcm =
          physicscut::ParseWav16kMono(Wav(1, 16, 16000, samples, size));
      if (!pcm) QFAIL("no pcm");
      QCOMPARE(pcm->size(), std::size_t{2});
    }
  }

  void readsFloatWav() {
    const float v = 0.25F;
    QByteArray samples(4, '\0');
    std::memcpy(samples.data(), &v, 4);
    const auto pcm = physicscut::ParseWav16kMono(Wav(3, 32, 16000, samples, 4));
    if (!pcm) QFAIL("no pcm");
    QCOMPARE(pcm->at(0), 0.25F);
  }

  void leavesOtherAudioToFfmpeg() {
    QVERIFY(!physicscut::ParseWav16kMono(Wav(1, 16, 44100, Le16(1), 2)));
    QVERIFY(!physicscut::ParseWav16kMono(Wav(1, 24, 16000, "abc", 3)));
    QVERIFY(!physicscut::ParseWav16kMono("ID3\x04 mp3 bytes"));
    QVERIFY(!physicscut::ParseWav16kMono("RIFF"));
  }

  void rejectsOversizedWav() {
    const QByteArray pcm16 = Le16(0) + Le16(100) + Le16(200) + Le16(300);
    bool too_large = false;
    QVERIFY(!physicscut::ParseWav16kMono(
        Wav(1, 16, 16000, pcm16, static_cast<quint32>(pcm16.size())), 12,
        &too_large));
    QVERIFY(too_large);

    const QByteArray f32(16, '\0');
    too_large = false;
    QVERIFY(!physicscut::ParseWav16kMono(
        Wav(3, 32, 16000, f32, static_cast<quint32>(f32.size())), 12,
        &too_large));
    QVERIFY(too_large);

    const auto ok = physicscut::ParseWav16kMono(
        Wav(1, 16, 16000, pcm16, static_cast<quint32>(pcm16.size())), 16,
        &too_large);
    if (!ok) QFAIL("expected pcm");
    QVERIFY(!too_large);
    QCOMPARE(ok->size(), std::size_t{4});
  }

  void parsesMultipart() {
    const QByteArray body =
        "preamble\r\n"
        "--b0und\r\n"
        "Content-Disposition: form-data; name=\"model\"\r\n\r\n"
        "base.bin\r\n"
        "--b0und\r\n"
        "content-disposition: form-data; name=\"file\"; filename=\"a.wav\"\r\n"
        "Content-Type: audio/wav\r\n\r\n"
        "x\r\n--b0un\r\ny\r\n"
        "--b0und--\r\n";
    const auto parts =
        physicscut::ParseMultipart(body, "multipart/form-data; boundary=b0und");
    if (!parts) QFAIL("no parts");
    QCOMPARE(parts->size(), std::size_t{2});
    QCOMPARE(parts->at(0).name, QByteArray("model"));
    QCOMPARE(parts->at(0).body, QByteArray("base.bin"));
    QCOMPARE(parts->at(1).name, QByteArray("file"));
    QCOMPARE(parts->at(1).filename, QByteArray("a.wav"));
    QCOMPARE(parts->at(1).body, QByteArray("x\r\n--b0un\r\ny"));
  }

  void rejectsBrokenMultipart() {
    const QByteArray ct = "multipart/form-data; boundary=\"q\"";
    QVERIFY(!physicscut::ParseMultipart("--q\r\nname: x\r\n\r\nbody", ct));
    QVERIFY(!physicscut::ParseMultipart("--q--", "multipart/form-data"));
    QVERIFY(physicscut::ParseMultipart("--q--", ct).has_value());
  }

  void splitsServerSentEvents() {
    QByteArray buf =
        "data: {\"a\":1}\n\ndata: {\"b\"\r\ndata: :2}\r\n\r\ndata: {\"c";
    const auto events = physicscut::TakeSseEvents(buf);
    QCOMPARE(events.size(), std::size_t{2});
    QCOMPARE(events.at(0), QByteArray("{\"a\":1}"));
    QCOMPARE(events.at(1), QByteArray("{\"b\"\n:2}"));
    QCOMPARE(buf, QByteArray("data: {\"c"));
  }
};

QTEST_GUILESS_MAIN(SttApiTest)
#include "stt_api_test.moc"
