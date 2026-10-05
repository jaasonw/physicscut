#include "stt.h"

#include <ggml-backend.h>
#include <parakeet.h>
#include <whisper.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdio>
#include <filesystem>
#include <thread>

#ifdef _WIN32
#include <windows.h>
// windows.h first
#include <psapi.h>
#endif

namespace pbsub {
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
  ggml_log_set(LogErrorsOnly, nullptr);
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
    case Engine::kVad:
      return nullptr;
  }
  return nullptr;
}

}  // namespace pbsub
