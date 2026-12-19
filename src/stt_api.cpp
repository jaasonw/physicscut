#include "stt_api.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QtEndian>
#include <cstring>

namespace physicscut {
namespace {

// Value of `key=` in a `; `-separated header like Content-Disposition.
QByteArray HeaderParam(QByteArrayView header, QByteArrayView key) {
  for (QByteArrayView token : QByteArray(header).split(';')) {
    token = token.trimmed();
    if (token.size() > key.size() && token.at(key.size()) == '=' &&
        token.first(key.size()).compare(key, Qt::CaseInsensitive) == 0) {
      QByteArrayView v = token.sliced(key.size() + 1).trimmed();
      if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
        v = v.sliced(1, v.size() - 2);
      }
      return v.toByteArray();
    }
  }
  return {};
}

template <typename T>
T Le(QByteArrayView b, qsizetype at) {
  return qFromLittleEndian<T>(b.sliced(at, sizeof(T)).data());
}

struct WavFormat {
  quint16 format = 0;  // 1 PCM, 3 IEEE float
  quint16 bits = 0;
};

// The "fmt " chunk body, if it is 16 kHz mono PCM16 or float32.
std::optional<WavFormat> ReadFmt(QByteArrayView fmt) {
  if (fmt.size() < 16) return std::nullopt;
  WavFormat f{.format = Le<quint16>(fmt, 0), .bits = Le<quint16>(fmt, 14)};
  // WAVE_FORMAT_EXTENSIBLE keeps the real format in its sub-format GUID.
  if (f.format == 0xFFFE && fmt.size() >= 26) f.format = Le<quint16>(fmt, 24);
  const bool ok =
      Le<quint16>(fmt, 2) == 1 && Le<quint32>(fmt, 4) == 16000 &&
      ((f.format == 1 && f.bits == 16) || (f.format == 3 && f.bits == 32));
  return ok ? std::optional(f) : std::nullopt;
}

bool ExceedsDecodedLimit(qsizetype data_bytes, WavFormat f,
                         std::size_t max_bytes) {
  const auto sample_bytes = static_cast<std::size_t>(f.format == 1 ? 2 : 4);
  const auto samples = static_cast<std::size_t>(data_bytes) / sample_bytes;
  return samples > max_bytes / sizeof(float);
}

std::vector<float> ReadSamples(QByteArrayView data, WavFormat f) {
  std::vector<float> pcm;
  if (f.format == 1) {
    pcm.resize(static_cast<std::size_t>(data.size() / 2));
    for (std::size_t i = 0; i < pcm.size(); ++i) {
      pcm[i] =
          static_cast<float>(Le<qint16>(data, static_cast<qsizetype>(i * 2))) /
          32768.0F;
    }
  } else {
    pcm.resize(static_cast<std::size_t>(data.size() / 4));
    std::memcpy(pcm.data(), data.data(), pcm.size() * sizeof(float));
  }
  return pcm;
}

}  // namespace

ModelFiles ScanModels(const QString& dir) {
  ModelFiles out;
  for (const QFileInfo& f :
       QDir(dir).entryInfoList({"*.bin", "*.gguf"}, QDir::Files, QDir::Name)) {
    switch (EngineOf(f.fileName().toStdString())) {
      case Engine::kVad:
        out.vad = f.absoluteFilePath();  // newest version sorts last
        break;
      case Engine::kDiarizer:
        out.diarizer = f.absoluteFilePath();
        break;
      case Engine::kProjector:  // loads with its model
        break;
      case Engine::kWhisper:
      case Engine::kParakeet:
      case Engine::kQwenAsr:
        out.speech.push_back(f);
        break;
    }
  }
  return out;
}

std::optional<std::vector<FormPart>> ParseMultipart(
    QByteArrayView body, QByteArrayView content_type) {
  const QByteArray boundary = HeaderParam(content_type, "boundary");
  if (boundary.isEmpty()) return std::nullopt;
  const QByteArray delim = "--" + boundary;
  const QByteArray next = "\r\n" + delim;
  qsizetype pos = body.indexOf(delim);
  if (pos < 0) return std::nullopt;
  pos += delim.size();
  std::vector<FormPart> parts;
  for (;;) {
    if (body.sliced(pos).startsWith("--")) return parts;
    if (!body.sliced(pos).startsWith("\r\n")) return std::nullopt;
    pos += 2;
    const qsizetype head_end = body.indexOf("\r\n\r\n", pos);
    if (head_end < 0) return std::nullopt;
    FormPart part;
    for (const QByteArray& line :
         body.sliced(pos, head_end - pos).toByteArray().split('\n')) {
      const qsizetype colon = line.indexOf(':');
      if (colon < 0) continue;
      if (line.first(colon).trimmed().compare("Content-Disposition",
                                              Qt::CaseInsensitive) == 0) {
        const QByteArray value = line.sliced(colon + 1).trimmed();
        part.name = HeaderParam(value, "name");
        part.filename = HeaderParam(value, "filename");
      }
    }
    const qsizetype start = head_end + 4;
    const qsizetype end = body.indexOf(next, start);
    if (end < 0) return std::nullopt;
    part.body = body.sliced(start, end - start).toByteArray();
    parts.push_back(std::move(part));
    pos = end + next.size();
  }
}

std::optional<std::vector<float>> ParseWav16kMono(QByteArrayView wav,
                                                  std::size_t max_bytes,
                                                  bool* too_large) {
  if (too_large != nullptr) *too_large = false;
  if (wav.size() < 12 || !wav.startsWith("RIFF") ||
      wav.sliced(8, 4) != QByteArrayView("WAVE")) {
    return std::nullopt;
  }
  std::optional<WavFormat> fmt;
  for (qsizetype at = 12; at + 8 <= wav.size();) {
    const QByteArrayView id = wav.sliced(at, 4);
    const qint64 size = Le<quint32>(wav, at + 4);
    const qsizetype body_at = at + 8;
    const qint64 rest = wav.size() - body_at;
    // Streamed WAVs leave the data size 0 or 0xFFFFFFFF: read to the end.
    const QByteArrayView body =
        wav.sliced(body_at, size == 0 || size > rest ? rest : size);
    if (id == QByteArrayView("fmt ")) {
      fmt = ReadFmt(body);
      if (!fmt) return std::nullopt;
    } else if (id == QByteArrayView("data")) {
      if (!fmt) return std::nullopt;
      if (ExceedsDecodedLimit(body.size(), *fmt, max_bytes)) {
        if (too_large != nullptr) *too_large = true;
        return std::nullopt;
      }
      return ReadSamples(body, *fmt);
    }
    at = body_at + size + (size & 1);  // chunks are word-aligned
  }
  return std::nullopt;
}

QByteArray TranscriptJson(const std::vector<Caption>& captions,
                          double duration_s) {
  QJsonArray segments;
  QStringList text;
  for (const Caption& c : captions) {
    const QString t = QString::fromStdString(c.text);
    QJsonObject seg{{"id", static_cast<int>(segments.size())},
                    {"start", static_cast<double>(c.start) / 1000.0},
                    {"end", static_cast<double>(c.end) / 1000.0},
                    {"text", t}};
    if (c.speaker > 0) seg.insert("speaker", c.speaker);
    segments.append(seg);
    text.append(t);
  }
  return QJsonDocument(QJsonObject{{"task", "transcribe"},
                                   {"duration", duration_s},
                                   {"text", text.join(' ')},
                                   {"segments", segments}})
      .toJson(QJsonDocument::Compact);
}

std::vector<QByteArray> TakeSseEvents(QByteArray& buf) {
  buf.replace("\r\n", "\n");
  std::vector<QByteArray> events;
  for (qsizetype end = buf.indexOf("\n\n"); end >= 0;
       end = buf.indexOf("\n\n")) {
    QByteArray data;
    for (const QByteArray& line : buf.first(end).split('\n')) {
      if (!line.startsWith("data:")) continue;
      QByteArrayView v = QByteArrayView(line).sliced(5);
      if (v.startsWith(' ')) v = v.sliced(1);
      if (!data.isEmpty()) data += '\n';
      data += v;
    }
    if (!data.isEmpty()) events.push_back(std::move(data));
    buf.remove(0, end + 2);
  }
  return events;
}

}  // namespace physicscut
