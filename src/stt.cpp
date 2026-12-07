#include "stt.h"

#include <ggml-backend.h>
#include <llama.h>
#include <mtmd-helper.h>
#include <mtmd.h>
#include <parakeet.h>
#include <whisper.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <windows.h>
// windows.h first
#include <psapi.h>
#endif

namespace physicscut {
namespace {

// Callback state shared with the C APIs through a void*.
struct Hooks {
  const SttProgress* progress;
  const std::atomic<bool>* abort;
};

void OnProgress(int percent, void* user) {
  const auto* h = static_cast<Hooks*>(user);
  if (*h->progress) (*h->progress)(percent);
}

bool OnAbort(void* user) { return static_cast<Hooks*>(user)->abort->load(); }

void LogErrorsOnly(ggml_log_level level, const char* text, void* /*user*/) {
  if (level == GGML_LOG_LEVEL_ERROR) std::fputs(text, stderr);
}

int Threads() {
  return static_cast<int>(
      std::clamp(std::thread::hardware_concurrency(), 1U, 8U));
}

std::string Trimmed(const char* text) {
  std::string_view s = text == nullptr ? "" : text;
  const auto b = s.find_first_not_of(' ');
  if (b == std::string_view::npos) return {};
  const auto e = s.find_last_not_of(' ');
  return std::string(s.substr(b, e - b + 1));
}

// whisper.cpp and parakeet report time in centiseconds.
constexpr Ms kCs = 10;

class WhisperModel final : public SttModel {
 public:
  explicit WhisperModel(whisper_context* ctx) : ctx_(ctx) {}
  WhisperModel(const WhisperModel&) = delete;
  WhisperModel& operator=(const WhisperModel&) = delete;
  WhisperModel(WhisperModel&&) = delete;
  WhisperModel& operator=(WhisperModel&&) = delete;
  ~WhisperModel() override { whisper_free(ctx_); }

  std::optional<std::vector<Caption>> Run(
      std::span<const float> pcm, const SttOptions& options,
      const SttProgress& progress, const std::atomic<bool>& abort) override {
    Hooks hooks{.progress = &progress, .abort = &abort};
    whisper_full_params p =
        whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
    p.n_threads = Threads();
    p.language = options.language.c_str();
    p.translate = options.translate;
    p.print_progress = false;
    p.print_realtime = false;
    p.print_timestamps = false;
    // Caption-sized segments, split between words.
    p.token_timestamps = true;
    p.max_len = 42;
    p.split_on_word = true;
    p.suppress_nst = true;
    if (!options.vad_model.empty()) {
      p.vad = true;
      p.vad_model_path = options.vad_model.c_str();
    }
    p.progress_callback = [](whisper_context*, whisper_state*, int percent,
                             void* user) { OnProgress(percent, user); };
    p.progress_callback_user_data = &hooks;
    p.abort_callback = OnAbort;
    p.abort_callback_user_data = &hooks;

    if (pcm.size() > INT_MAX ||
        whisper_full(ctx_, p, pcm.data(), static_cast<int>(pcm.size())) != 0 ||
        abort) {
      return std::nullopt;
    }
    std::vector<Caption> out;
    const int n = whisper_full_n_segments(ctx_);
    for (int i = 0; i < n; ++i) {
      std::string text = Trimmed(whisper_full_get_segment_text(ctx_, i));
      if (text.empty()) continue;
      out.push_back({.start = whisper_full_get_segment_t0(ctx_, i) * kCs,
                     .end = whisper_full_get_segment_t1(ctx_, i) * kCs,
                     .text = std::move(text)});
    }
    return out;
  }

 private:
  whisper_context* ctx_;
};

class ParakeetModel final : public SttModel {
 public:
  explicit ParakeetModel(parakeet_context* ctx) : ctx_(ctx) {}
  ParakeetModel(const ParakeetModel&) = delete;
  ParakeetModel& operator=(const ParakeetModel&) = delete;
  ParakeetModel(ParakeetModel&&) = delete;
  ParakeetModel& operator=(ParakeetModel&&) = delete;
  ~ParakeetModel() override { parakeet_free(ctx_); }

  std::optional<std::vector<Caption>> Run(
      std::span<const float> pcm, const SttOptions& /*options*/,
      const SttProgress& progress, const std::atomic<bool>& abort) override {
    Hooks hooks{.progress = &progress, .abort = &abort};
    parakeet_full_params p =
        parakeet_full_default_params(PARAKEET_SAMPLING_GREEDY);
    p.n_threads = Threads();
    p.progress_callback = [](parakeet_context*, parakeet_state*, int percent,
                             void* user) { OnProgress(percent, user); };
    p.progress_callback_user_data = &hooks;
    p.abort_callback = OnAbort;
    p.abort_callback_user_data = &hooks;

    if (pcm.size() > INT_MAX ||
        parakeet_full(ctx_, p, pcm.data(), static_cast<int>(pcm.size())) != 0 ||
        abort) {
      return std::nullopt;
    }
    // Parakeet segments are whole sentences; regroup its subword tokens into
    // caption-sized lines.
    std::vector<Word> words;
    const int n = parakeet_full_n_segments(ctx_);
    for (int i = 0; i < n; ++i) {
      const int tokens = parakeet_full_n_tokens(ctx_, i);
      for (int t = 0; t < tokens; ++t) {
        const parakeet_token_data d = parakeet_full_get_token_data(ctx_, i, t);
        const char* raw = parakeet_full_get_token_text(ctx_, i, t);
        std::string text = raw == nullptr ? "" : raw;
        // SentencePiece marks word starts with U+2581.
        constexpr std::string_view kMark = "\xE2\x96\x81";
        if (text.starts_with(kMark)) text.replace(0, kMark.size(), " ");
        if (d.is_word_start && !text.starts_with(' ')) text.insert(0, " ");
        if (text.empty()) continue;
        words.push_back(
            {.start = d.t0 * kCs, .end = d.t1 * kCs, .text = std::move(text)});
      }
    }
    return GroupWords(words);
  }

 private:
  parakeet_context* ctx_;
};

// Deleters so partly built llama/mtmd state frees itself on any early return.
struct Free {
  void operator()(llama_model* p) const { llama_model_free(p); }
  void operator()(llama_context* p) const { llama_free(p); }
  void operator()(llama_sampler* p) const { llama_sampler_free(p); }
  void operator()(mtmd_context* p) const { mtmd_free(p); }
  void operator()(mtmd_bitmap* p) const { mtmd_bitmap_free(p); }
  void operator()(mtmd_input_chunks* p) const { mtmd_input_chunks_free(p); }
  void operator()(whisper_vad_context* p) const { whisper_vad_free(p); }
  void operator()(whisper_vad_segments* p) const {
    whisper_vad_free_segments(p);
  }
};
template <typename T>
using Owned = std::unique_ptr<T, Free>;

constexpr int kSampleRate = 16'000;
// Qwen3-ASR handles up to ~30 s per pass; longer speech is split.
constexpr int kMaxSegmentS = 25;

// Speech spans in ms via Silero VAD, or fixed windows without a VAD model.
std::vector<Range> SpeechSegments(std::span<const float> pcm,
                                  const std::string& vad_model) {
  std::vector<Range> out;
  const auto total = static_cast<Ms>(pcm.size()) * 1000 / kSampleRate;
  if (!vad_model.empty()) {
    const Owned<whisper_vad_context> vad(whisper_vad_init_from_file_with_params(
        vad_model.c_str(), whisper_vad_default_context_params()));
    if (vad != nullptr) {
      whisper_vad_params p = whisper_vad_default_params();
      p.max_speech_duration_s = kMaxSegmentS;
      const Owned<whisper_vad_segments> segs(whisper_vad_segments_from_samples(
          vad.get(), p, pcm.data(), static_cast<int>(pcm.size())));
      if (segs != nullptr) {
        const int n = whisper_vad_segments_n_segments(segs.get());
        for (int i = 0; i < n; ++i) {
          // Centiseconds, like the rest of whisper.cpp.
          const Ms t0 = std::llround(
              whisper_vad_segments_get_segment_t0(segs.get(), i) * 10.0);
          const Ms t1 = std::llround(
              whisper_vad_segments_get_segment_t1(segs.get(), i) * 10.0);
          if (t1 > t0) {
            out.push_back({.start = t0, .end = std::min(t1, total)});
          }
        }
        return out;
      }
    }
  }
  for (Ms t = 0; t < total; t += Ms{kMaxSegmentS} * 1000) {
    out.push_back(
        {.start = t, .end = std::min(total, t + Ms{kMaxSegmentS} * 1000)});
  }
  return out;
}

// Alibaba Qwen3-ASR through llama.cpp's multimodal API. It returns text
// without timestamps, so speech is cut into VAD segments and each segment's
// words are spread over its span.
class QwenAsrModel final : public SttModel {
 public:
  QwenAsrModel(Owned<llama_model> model, Owned<llama_context> ctx,
               Owned<mtmd_context> mtmd, std::string prompt)
      : model_(std::move(model)),
        ctx_(std::move(ctx)),
        mtmd_(std::move(mtmd)),
        sampler_(llama_sampler_init_greedy()),
        prompt_(std::move(prompt)) {}

  std::optional<std::vector<Caption>> Run(
      std::span<const float> pcm, const SttOptions& options,
      const SttProgress& progress, const std::atomic<bool>& abort) override {
    if (pcm.size() > INT_MAX) return std::nullopt;
    const std::vector<Range> segments = SpeechSegments(pcm, options.vad_model);
    std::vector<Word> words;
    for (std::size_t i = 0; i < segments.size(); ++i) {
      if (abort) return std::nullopt;
      if (progress) progress(static_cast<int>(i * 100 / segments.size()));
      const Range& r = segments[i];
      const auto from = static_cast<std::size_t>(r.start * kSampleRate / 1000);
      const auto to = std::min(
          pcm.size(), static_cast<std::size_t>(r.end * kSampleRate / 1000));
      if (to <= from) continue;
      const auto text = Transcribe(pcm.subspan(from, to - from), abort);
      if (!text) return std::nullopt;
      std::ranges::move(SpreadWords(ParseQwenAsr(*text), r.start, r.end),
                        std::back_inserter(words));
    }
    // ponytail: scripts without spaces (CJK) become one caption per segment;
    // split by character if those languages matter.
    return GroupWords(words);
  }

 private:
  static constexpr int kBatch = 2048;
  static constexpr int kMaxTokens = 512;

  std::optional<std::string> Transcribe(std::span<const float> audio,
                                        const std::atomic<bool>& abort) {
    llama_memory_clear(llama_get_memory(ctx_.get()), true);
    const Owned<mtmd_bitmap> bitmap(
        mtmd_bitmap_init_from_audio(audio.size(), audio.data()));
    const Owned<mtmd_input_chunks> chunks(mtmd_input_chunks_init());
    const mtmd_input_text text{.text = prompt_.c_str(),
                               .text_len = prompt_.size(),
                               .add_special = true,
                               .parse_special = true};
    const std::array<const mtmd_bitmap*, 1> bitmaps{bitmap.get()};
    llama_pos past = 0;
    if (mtmd_tokenize(mtmd_.get(), chunks.get(), &text, bitmaps.data(),
                      bitmaps.size()) != 0 ||
        mtmd_helper_eval_chunks(mtmd_.get(), ctx_.get(), chunks.get(), 0, 0,
                                kBatch, true, &past) != 0) {
      return std::nullopt;
    }
    const llama_vocab* vocab = llama_model_get_vocab(model_.get());
    std::string out;
    std::array<char, 256> piece{};
    for (int i = 0; i < kMaxTokens; ++i) {
      if (abort) return std::nullopt;
      llama_token token = llama_sampler_sample(sampler_.get(), ctx_.get(), -1);
      if (llama_vocab_is_eog(vocab, token)) break;
      // special=true keeps the <asr_text> marker ParseQwenAsr looks for.
      const int n = llama_token_to_piece(
          vocab, token, piece.data(), static_cast<int>(piece.size()), 0, true);
      if (n > 0) out.append(piece.data(), static_cast<std::size_t>(n));
      if (llama_decode(ctx_.get(), llama_batch_get_one(&token, 1)) != 0) {
        return std::nullopt;
      }
    }
    return out;
  }

  Owned<llama_model> model_;
  Owned<llama_context> ctx_;
  Owned<mtmd_context> mtmd_;
  Owned<llama_sampler> sampler_;
  std::string prompt_;
};

std::unique_ptr<SttModel> LoadQwenAsr(const std::filesystem::path& path) {
  std::vector<std::string> files;
  std::error_code ec;
  for (const auto& e :
       std::filesystem::directory_iterator(path.parent_path(), ec)) {
    files.push_back(e.path().filename().string());
  }
  const std::string projector = FindProjector(path.filename().string(), files);
  if (projector.empty()) return nullptr;

  llama_model_params mp = llama_model_default_params();
  mp.n_gpu_layers = 999;
  Owned<llama_model> model(
      llama_model_load_from_file(path.string().c_str(), mp));
  if (model == nullptr) return nullptr;
  llama_context_params cp = llama_context_default_params();
  cp.n_ctx = 4096;
  cp.n_batch = 2048;
  cp.n_ubatch = 2048;
  cp.n_threads = Threads();
  Owned<llama_context> ctx(llama_init_from_model(model.get(), cp));
  mtmd_context_params mtp = mtmd_context_params_default();
  mtp.use_gpu = true;
  mtp.print_timings = false;
  mtp.warmup = false;
  mtp.n_threads = Threads();
  Owned<mtmd_context> mtmd(mtmd_init_from_file(
      (path.parent_path() / projector).string().c_str(), model.get(), mtp));
  if (ctx == nullptr || mtmd == nullptr || !mtmd_support_audio(mtmd.get())) {
    return nullptr;
  }

  // The user turn is just the audio; the model answers with its transcript.
  const std::string content = mtmd_default_marker();
  const llama_chat_message msg{.role = "user", .content = content.c_str()};
  std::string prompt(1024, '\0');
  const int len = llama_chat_apply_template(
      llama_model_chat_template(model.get(), nullptr), &msg, 1, true,
      prompt.data(), static_cast<int>(prompt.size()));
  if (len <= 0 || std::cmp_greater(len, prompt.size())) return nullptr;
  prompt.resize(static_cast<std::size_t>(len));
  return std::make_unique<QwenAsrModel>(std::move(model), std::move(ctx),
                                        std::move(mtmd), std::move(prompt));
}

#ifdef _WIN32
// Backend DLLs sit beside ggml-base, which need not be beside the exe (e.g.
// MSYS2). Taking a ggml function's address would give mingw's import thunk in
// our own exe, so find the loaded module by name instead.
std::filesystem::path GgmlDir() {
  std::array<HMODULE, 1024> mods{};
  DWORD needed = 0;
  if (K32EnumProcessModules(GetCurrentProcess(), mods.data(),
                            static_cast<DWORD>(sizeof(mods)), &needed) == 0) {
    return {};
  }
  const std::size_t n =
      std::min<std::size_t>(needed / sizeof(HMODULE), mods.size());
  for (std::size_t i = 0; i < n; ++i) {
    std::wstring path(MAX_PATH, wchar_t{});
    const DWORD len = GetModuleFileNameW(mods.at(i), path.data(),
                                         static_cast<DWORD>(path.size()));
    if (len == 0 || len >= path.size()) continue;
    path.resize(len);
    const std::filesystem::path p(path);
    if (p.filename().wstring().starts_with(L"ggml-base"))
      return p.parent_path();
  }
  return {};
}
#endif

}  // namespace

void LoadBackends() {
  whisper_log_set(LogErrorsOnly, nullptr);
  parakeet_log_set(LogErrorsOnly, nullptr);
  llama_log_set(LogErrorsOnly, nullptr);
  mtmd_helper_log_set(LogErrorsOnly, nullptr);
  ggml_log_set(LogErrorsOnly, nullptr);
  llama_backend_init();
#ifdef _WIN32
  const std::filesystem::path dir = GgmlDir();
  if (!dir.empty()) {
    const std::u8string utf8 = dir.u8string();
    // char8_t to char: same bytes, ggml wants UTF-8 in a char*.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    const auto* path = reinterpret_cast<const char*>(utf8.c_str());
    ggml_backend_load_all_from_path(path);
    return;
  }
#endif
  ggml_backend_load_all();
}

std::unique_ptr<SttModel> SttModel::Load(const std::string& path) {
  const std::string name = std::filesystem::path(path).filename().string();
  switch (EngineOf(name)) {
    case Engine::kWhisper: {
      whisper_context* ctx = whisper_init_from_file_with_params(
          path.c_str(), whisper_context_default_params());
      return ctx == nullptr ? nullptr : std::make_unique<WhisperModel>(ctx);
    }
    case Engine::kParakeet: {
      parakeet_context* ctx = parakeet_init_from_file_with_params(
          path.c_str(), parakeet_context_default_params());
      return ctx == nullptr ? nullptr : std::make_unique<ParakeetModel>(ctx);
    }
    case Engine::kQwenAsr:
      return LoadQwenAsr(path);
    case Engine::kVad:
    case Engine::kProjector:
    case Engine::kDiarizer:
      return nullptr;
  }
  return nullptr;
}

}  // namespace physicscut
