#include "remote_stt.h"

#include <QHttpPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

namespace physicscut {
namespace {

Ms SecToMs(double sec) {
  return std::max<Ms>(0, static_cast<Ms>(std::llround(sec * 1000.0)));
}

void AddField(QHttpMultiPart* mp, const QByteArray& name,
              const QByteArray& value) {
  QHttpPart part;
  part.setHeader(QNetworkRequest::ContentDispositionHeader,
                 QByteArray("form-data; name=\"") + name + "\"");
  part.setBody(value);
  mp->append(part);
}

QString SpeakerKey(const QJsonValue& val) {
  if (val.isString()) return val.toString().trimmed();
  if (val.isDouble()) return QString::number(val.toInt());
  return {};
}

int SpeakerIdFor(const QJsonValue& val,
                 std::unordered_map<std::string, int>& seen) {
  const std::string key = SpeakerKey(val).toStdString();
  if (key.empty()) return 0;
  const auto [it, inserted] =
      seen.emplace(key, static_cast<int>(seen.size()) + 1);
  return it->second;
}

QString ExtractApiError(const QJsonObject& root) {
  const QJsonValue err = root.value("error");
  if (err.isObject()) {
    const QString msg = err.toObject().value("message").toString().trimmed();
    if (!msg.isEmpty()) return msg;
  }
  if (err.isString()) {
    const QString msg = err.toString().trimmed();
    if (!msg.isEmpty()) return msg;
  }
  return root.value("detail").toString().trimmed();
}

RemoteUsage ParseUsage(const QJsonObject& root) {
  RemoteUsage u;
  const QJsonObject obj = root.value("usage").toObject();
  if (obj.isEmpty()) return u;
  u.input_tokens = obj.value("input_tokens").toInteger(0);
  u.output_tokens = obj.value("output_tokens").toInteger(0);
  u.total_tokens = obj.value("total_tokens").toInteger(0);
  if (u.total_tokens == 0 && (u.input_tokens > 0 || u.output_tokens > 0)) {
    u.total_tokens = u.input_tokens + u.output_tokens;
  }
  u.seconds = obj.value("seconds").toDouble(0);
  if (obj.contains("cost") && obj.value("cost").isDouble()) {
    const double c = obj.value("cost").toDouble(-1);
    if (c >= 0) u.cost_usd = c;
  }
  return u;
}

RemoteTranscript ParseWords(const QJsonArray& arr) {
  struct TimedWord {
    Word word;
    int speaker = 0;
  };
  std::unordered_map<std::string, int> speakers;
  std::vector<TimedWord> items;
  items.reserve(static_cast<std::size_t>(arr.size()));
  for (const QJsonValue v : arr) {
    const QJsonObject o = v.toObject();
    const QString w = o.value("word").toString().trimmed();
    if (w.isEmpty()) continue;
    const Ms start = SecToMs(o.value("start").toDouble());
    const Ms end = std::max(start, SecToMs(o.value("end").toDouble()));
    const int spk = SpeakerIdFor(o.value("speaker"), speakers);
    items.push_back(
        {.word = {.start = start, .end = end, .text = " " + w.toStdString()},
         .speaker = spk});
  }
  RemoteTranscript out;
  out.speakers = static_cast<int>(speakers.size());
  if (out.speakers == 0) {
    std::vector<Word> plain;
    plain.reserve(items.size());
    for (TimedWord& tw : items) plain.push_back(std::move(tw.word));
    out.captions = GroupWords(plain);
    return out;
  }
  // Group contiguous runs of the same speaker so speaker turns stay clean.
  for (std::size_t i = 0; i < items.size();) {
    const int spk = items[i].speaker;
    std::vector<Word> run;
    while (i < items.size() && items[i].speaker == spk) {
      run.push_back(std::move(items[i].word));
      ++i;
    }
    for (Caption& c : GroupWords(run)) {
      c.speaker = spk;
      out.captions.push_back(std::move(c));
    }
  }
  return out;
}

RemoteTranscript ParseSegments(const QJsonArray& arr) {
  RemoteTranscript out;
  std::unordered_map<std::string, int> speakers;
  for (const QJsonValue v : arr) {
    const QJsonObject o = v.toObject();
    const QString text = o.value("text").toString().trimmed();
    if (text.isEmpty()) continue;
    const Ms start = SecToMs(o.value("start").toDouble());
    const Ms end = std::max(start + 1, SecToMs(o.value("end").toDouble()));
    const int spk = SpeakerIdFor(o.value("speaker"), speakers);
    out.captions.push_back({.start = start,
                            .end = end,
                            .text = text.toStdString(),
                            .speaker = spk});
  }
  out.speakers = static_cast<int>(speakers.size());
  return out;
}

QString StripEndpointSuffix(QString s) {
  s = s.trimmed();
  while (s.endsWith('/')) s.chop(1);
  for (const QString& suffix :
       {QStringLiteral("/audio/transcriptions/models"),
        QStringLiteral("/audio/transcriptions"),
        QStringLiteral("/audio/translations"), QStringLiteral("/models")}) {
    if (s.endsWith(suffix)) {
      s.chop(suffix.size());
      break;
    }
  }
  return s;
}

bool LooksLikeSttModel(const QString& id) {
  constexpr std::array kKeywords{
      QLatin1StringView("whisper"), QLatin1StringView("transcribe"),
      QLatin1StringView("stt"),     QLatin1StringView("asr"),
      QLatin1StringView("voxtral"), QLatin1StringView("parakeet"),
      QLatin1StringView("scribe"),  QLatin1StringView("nova-")};
  const QString low = id.toLower();
  return std::ranges::any_of(
      kKeywords, [&](QLatin1StringView kw) { return low.contains(kw); });
}

RemoteModelInfo ParseOpenRouterModel(const QJsonObject& o) {
  RemoteModelInfo info;
  info.id = o.value("id").toString().trimmed();
  info.name = o.value("name").toString().trimmed();
  if (info.name.isEmpty()) info.name = info.id;
  info.can_diarize = info.id.contains("diarize", Qt::CaseInsensitive);
  info.verbose_json = false;
  for (const QJsonValue mv : o.value("output_modalities").toArray()) {
    const QJsonObject mo = mv.toObject();
    if (mo.value("type").toString() != "transcription") continue;
    const QJsonObject params = mo.value("supported_parameters").toObject();
    if (params.contains("diarize")) info.can_diarize = true;
    for (const QJsonValue fmt :
         params.value("response_format").toObject().value("values").toArray()) {
      if (fmt.toString() == "verbose_json") info.verbose_json = true;
    }
  }
  return info;
}

QString CleanApiKey(QString key) {
  key = key.trimmed();
  if (key.startsWith("Authorization:", Qt::CaseInsensitive)) {
    key = key.mid(14).trimmed();
  }
  if (const auto eq = key.indexOf('=');
      eq > 0 && key.left(eq).endsWith("_KEY", Qt::CaseInsensitive)) {
    key = key.mid(eq + 1).trimmed();
  }
  if (key.startsWith("Bearer ", Qt::CaseInsensitive)) {
    key = key.mid(7).trimmed();
  }
  if (key.size() >= 2 && ((key.front() == '"' && key.back() == '"') ||
                          (key.front() == '\'' && key.back() == '\''))) {
    key = key.mid(1, key.size() - 2).trimmed();
  }
  return key;
}

}  // namespace

QUrl TranscriptionsUrl(const QString& base_url) {
  QString s = base_url.trimmed();
  while (s.endsWith('/')) s.chop(1);
  if (s.isEmpty()) return {};
  if (!s.endsWith("/audio/transcriptions") &&
      !s.endsWith("/audio/translations")) {
    s += "/audio/transcriptions";
  }
  return QUrl::fromUserInput(s);
}

QUrl ModelsUrl(const QString& base_url) {
  const QString base = StripEndpointSuffix(base_url);
  if (base.isEmpty()) return {};
  const QUrl u = QUrl::fromUserInput(base);
  const QString suffix = u.host().toLower().contains("openrouter")
                             ? QStringLiteral("/audio/transcriptions/models")
                             : QStringLiteral("/models");
  return QUrl::fromUserInput(base + suffix);
}

std::vector<RemoteModelInfo> ParseRemoteModels(const QByteArray& body,
                                               const QUrl& models_url) {
  const QJsonDocument doc = QJsonDocument::fromJson(body);
  if (!doc.isObject()) return {};
  const bool openrouter =
      models_url.path().endsWith("/audio/transcriptions/models");
  std::vector<RemoteModelInfo> out;
  for (const QJsonValue v : doc.object().value("data").toArray()) {
    const QJsonObject o = v.toObject();
    if (openrouter) {
      RemoteModelInfo info = ParseOpenRouterModel(o);
      if (!info.id.isEmpty()) out.push_back(std::move(info));
      continue;
    }
    const QString id = o.value("id").toString().trimmed();
    if (id.isEmpty() || !LooksLikeSttModel(id)) continue;
    const bool diarize = id.contains("diarize", Qt::CaseInsensitive);
    const bool verbose =
        !id.contains("gpt-4o", Qt::CaseInsensitive) && !diarize;
    out.push_back({.id = id,
                   .name = id,
                   .can_diarize = diarize,
                   .verbose_json = verbose});
  }
  std::ranges::sort(out,
                    [](const RemoteModelInfo& a, const RemoteModelInfo& b) {
                      return a.id.compare(b.id, Qt::CaseInsensitive) < 0;
                    });
  return out;
}

QString ResolveApiKey(const QString& entered, const QUrl& url) {
  if (const QString k = CleanApiKey(entered); !k.isEmpty()) return k;
  const QString host = url.host().toLower();
  if (host.contains("openrouter")) {
    const QString k = CleanApiKey(qEnvironmentVariable("OPENROUTER_API_KEY"));
    if (!k.isEmpty()) return k;
  } else if (host.contains("groq")) {
    const QString k = CleanApiKey(qEnvironmentVariable("GROQ_API_KEY"));
    if (!k.isEmpty()) return k;
  }
  return CleanApiKey(qEnvironmentVariable("OPENAI_API_KEY"));
}

QString FormatUsage(const RemoteUsage& usage) {
  QStringList parts;
  if (usage.total_tokens > 0) {
    parts.append(QString("%1 tok").arg(usage.total_tokens));
  } else if (usage.seconds > 0) {
    parts.append(QString("%1 s").arg(usage.seconds, 0, 'f', 1));
  }
  if (usage.cost_usd >= 0) {
    const int digits = usage.cost_usd < 0.01 ? 4 : 3;
    parts.append(QString("$%1").arg(usage.cost_usd, 0, 'f', digits));
  }
  return parts.join(" · ");
}

std::optional<RemoteTranscript> ParseOpenAiTranscript(const QByteArray& body,
                                                      Ms duration_ms,
                                                      QString* error) {
  QJsonParseError pe{};
  const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
  if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
    if (error != nullptr) *error = "Invalid JSON response from server.";
    return std::nullopt;
  }
  const QJsonObject root = doc.object();
  if (const QString api_err = ExtractApiError(root); !api_err.isEmpty()) {
    if (error != nullptr) *error = api_err;
    return std::nullopt;
  }

  const RemoteUsage usage = ParseUsage(root);
  const QJsonArray seg_arr = root.value("segments").toArray();
  const QJsonArray word_arr = root.value("words").toArray();
  if (!seg_arr.isEmpty()) {
    RemoteTranscript segs = ParseSegments(seg_arr);
    if (segs.speakers > 0 || word_arr.isEmpty()) {
      segs.usage = usage;
      return segs;
    }
  }
  if (!word_arr.isEmpty()) {
    RemoteTranscript words = ParseWords(word_arr);
    words.usage = usage;
    return words;
  }
  const QString text = root.value("text").toString().trimmed();
  if (text.isEmpty()) {
    return RemoteTranscript{.captions = {}, .speakers = 0, .usage = usage};
  }
  const Ms dur = root.contains("duration")
                     ? SecToMs(root.value("duration").toDouble())
                     : std::max<Ms>(1'000, duration_ms);
  return RemoteTranscript{
      .captions = GroupWords(SpreadWords(text.toStdString(), 0, dur)),
      .speakers = 0,
      .usage = usage};
}

QHttpMultiPart* BuildTranscriptionMultipart(const QByteArray& audio,
                                            const QByteArray& filename,
                                            const QString& model,
                                            const QString& language,
                                            bool verbose_json, bool diarize,
                                            bool stream, QObject* parent) {
  auto* mp = new QHttpMultiPart(QHttpMultiPart::FormDataType, parent);
  QHttpPart file;
  file.setHeader(QNetworkRequest::ContentTypeHeader,
                 filename.endsWith(".wav") ? QByteArray("audio/wav")
                                           : QByteArray("audio/mpeg"));
  file.setHeader(QNetworkRequest::ContentDispositionHeader,
                 R"(form-data; name="file"; filename=")" + filename + '"');
  file.setBody(audio);
  mp->append(file);

  AddField(mp, "model", model.trimmed().toUtf8());
  const bool openai_diar =
      diarize && model.contains("diarize", Qt::CaseInsensitive);
  if (openai_diar) {
    AddField(mp, "response_format", "diarized_json");
  } else {
    AddField(mp, "response_format", verbose_json ? "verbose_json" : "json");
    if (verbose_json) {
      AddField(mp, "timestamp_granularities[]", "word");
      AddField(mp, "timestamp_granularities[]", "segment");
    }
    if (diarize) AddField(mp, "diarize", "true");
  }
  if (stream) AddField(mp, "stream", "true");
  const QString lang = language.trimmed();
  if (!lang.isEmpty() && lang != "auto") {
    AddField(mp, "language", lang.toUtf8());
  }
  return mp;
}

}  // namespace physicscut
