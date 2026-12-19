#pragma once

#include <QByteArray>
#include <QHttpMultiPart>
#include <QString>
#include <QUrl>
#include <optional>
#include <vector>

#include "captions.h"

namespace physicscut {

struct RemoteModelInfo {
  QString id;
  QString name;
  bool can_diarize = false;
  bool verbose_json = true;
};

struct RemoteUsage {
  qint64 input_tokens = 0;
  qint64 output_tokens = 0;
  qint64 total_tokens = 0;
  double seconds = 0;
  double cost_usd = -1;
};

struct RemoteTranscript {
  std::vector<Caption> captions;
  int speakers = 0;
  RemoteUsage usage;
};

// Normalizes a base URL ("https://openrouter.ai/api/v1") or full endpoint URL
// into the OpenAI-compatible transcriptions endpoint.
[[nodiscard]] QUrl TranscriptionsUrl(const QString& base_url);

// Models discovery URL: OpenRouter's dedicated /audio/transcriptions/models,
// or standard OpenAI-compatible /models for other providers.
[[nodiscard]] QUrl ModelsUrl(const QString& base_url);

// Parses GET /audio/transcriptions/models (OpenRouter) or GET /models (filtered
// to speech-to-text IDs for OpenAI/Groq/custom endpoints).
[[nodiscard]] std::vector<RemoteModelInfo> ParseRemoteModels(
    const QByteArray& body, const QUrl& models_url);

// Uses `entered` if non-empty, else checks provider-specific env vars
// (OPENROUTER_API_KEY / GROQ_API_KEY) and falls back to OPENAI_API_KEY.
[[nodiscard]] QString ResolveApiKey(const QString& entered, const QUrl& url);

// Formats token count, billed seconds, and USD cost into a compact summary.
[[nodiscard]] QString FormatUsage(const RemoteUsage& usage);

// Parses OpenAI-compatible verbose_json (words or segments), diarized_json,
// or plain json text, plus usage metadata when present.
[[nodiscard]] std::optional<RemoteTranscript> ParseOpenAiTranscript(
    const QByteArray& body, Ms duration_ms, QString* error);

// Builds a multipart/form-data payload for POST /audio/transcriptions.
// filename's extension sets the audio type: .wav, else MP3. stream asks for
// server-sent events.
[[nodiscard]] QHttpMultiPart* BuildTranscriptionMultipart(
    const QByteArray& audio, const QByteArray& filename, const QString& model,
    const QString& language, bool verbose_json, bool diarize, bool stream,
    QObject* parent);

}  // namespace physicscut
