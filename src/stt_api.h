#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QFileInfo>
#include <QString>
#include <optional>
#include <vector>

#include "captions.h"

// Wire format shared by physicscut-stt (the local OpenAI-compatible speech
// server) and the app that talks to it.
namespace physicscut {

// *.bin / *.gguf files of a models folder, sorted by name.
struct ModelFiles {
  std::vector<QFileInfo> speech;  // whisper, parakeet, Qwen3-ASR
  QString vad;                    // newest Silero VAD, or empty
  QString diarizer;               // Sortformer, or empty
};
[[nodiscard]] ModelFiles ScanModels(const QString& dir);

struct FormPart {
  QByteArray name;
  QByteArray filename;
  QByteArray body;
};

// multipart/form-data body -> its parts. nullopt when the Content-Type has no
// boundary or the body is cut short.
[[nodiscard]] std::optional<std::vector<FormPart>> ParseMultipart(
    QByteArrayView body, QByteArrayView content_type);

// Default cap for decoded 16 kHz mono float32 PCM (~2.3 hours).
inline constexpr std::size_t kMaxDecodedBytes = std::size_t{512} << 20;

// 16 kHz mono WAV, PCM16 or float32 -> samples. nullopt for any other WAV
// (the caller decodes those with ffmpeg). Sets *too_large when decoded float32
// output exceeds max_bytes. Tolerates the unknown chunk sizes ffmpeg writes
// when streaming to a pipe.
[[nodiscard]] std::optional<std::vector<float>> ParseWav16kMono(
    QByteArrayView wav, std::size_t max_bytes = kMaxDecodedBytes,
    bool* too_large = nullptr);

// verbose_json: full text, duration and one segment per caption, with
// "speaker" when known. The app's ParseOpenAiTranscript reads it back into
// the same captions.
[[nodiscard]] QByteArray TranscriptJson(const std::vector<Caption>& captions,
                                        double duration_s);

// Removes complete server-sent events from the front of buf and returns their
// data payloads; a partial event stays in buf.
[[nodiscard]] std::vector<QByteArray> TakeSseEvents(QByteArray& buf);

}  // namespace physicscut
