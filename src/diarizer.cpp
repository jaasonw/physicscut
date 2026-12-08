#include "diarizer.h"

#include <transcribe.h>

#include <algorithm>
#include <climits>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace physicscut {
namespace {

#ifdef _WIN32
using Handle = HMODULE;

Handle Open(const std::filesystem::path& path) {
  // Altered search path: the library's own ggml DLLs resolve from its folder.
  return LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
}
void* Symbol(Handle h, const char* name) {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): FARPROC.
  return reinterpret_cast<void*>(GetProcAddress(h, name));
}
void Close(Handle h) { FreeLibrary(h); }
#else
using Handle = void*;

Handle Open(const std::filesystem::path& path) {
#ifdef __APPLE__
  // macOS dyld has no dlmopen; two-level namespaces isolate symbols by image.
  return dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#else
  // A fresh link-map namespace keeps its libggml from binding to ours.
  return dlmopen(LM_ID_NEWLM, path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}
void* Symbol(Handle h, const char* name) { return dlsym(h, name); }
void Close(Handle h) { dlclose(h); }
#endif

template <typename F>
bool Bind(Handle h, const char* name, F& out) {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): dlsym-style.
  out = reinterpret_cast<F>(Symbol(h, name));
  return out != nullptr;
}

}  // namespace

struct Diarizer::Impl {
  Handle lib = nullptr;
  decltype(&transcribe_init_backends) init_backends = nullptr;
  decltype(&transcribe_status_string) status_string = nullptr;
  decltype(&transcribe_model_load_file) model_load = nullptr;
  decltype(&transcribe_model_free) model_free = nullptr;
  decltype(&transcribe_session_init) session_init = nullptr;
  decltype(&transcribe_session_free) session_free = nullptr;
  decltype(&transcribe_run_params_init) run_params_init = nullptr;
  decltype(&transcribe_run) run = nullptr;
  decltype(&transcribe_n_speaker_segments) n_turns = nullptr;
  decltype(&transcribe_speaker_segment_init) turn_init = nullptr;
  decltype(&transcribe_get_speaker_segment) get_turn = nullptr;
  transcribe_model* model = nullptr;
  transcribe_session* session = nullptr;

  Impl() = default;
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;
  Impl(Impl&&) = delete;
  Impl& operator=(Impl&&) = delete;
  ~Impl() {
    if (session != nullptr) session_free(session);
    if (model != nullptr) model_free(model);
    if (lib != nullptr) Close(lib);
  }

  bool BindAll() {
    return Bind(lib, "transcribe_init_backends", init_backends) &&
           Bind(lib, "transcribe_status_string", status_string) &&
           Bind(lib, "transcribe_model_load_file", model_load) &&
           Bind(lib, "transcribe_model_free", model_free) &&
           Bind(lib, "transcribe_session_init", session_init) &&
           Bind(lib, "transcribe_session_free", session_free) &&
           Bind(lib, "transcribe_run_params_init", run_params_init) &&
           Bind(lib, "transcribe_run", run) &&
           Bind(lib, "transcribe_n_speaker_segments", n_turns) &&
           Bind(lib, "transcribe_speaker_segment_init", turn_init) &&
           Bind(lib, "transcribe_get_speaker_segment", get_turn);
  }

  [[nodiscard]] std::string Why(int status) const {
    return status_string(status);
  }
};

Diarizer::Diarizer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Diarizer::~Diarizer() = default;

std::unique_ptr<Diarizer> Diarizer::Load(const std::filesystem::path& lib_dir,
                                         const std::string& model,
                                         std::string* error) {
  auto impl = std::make_unique<Impl>();
  impl->lib = Open(lib_dir / kTranscribeLib);
  if (impl->lib == nullptr) {
    *error = "Could not load " + (lib_dir / kTranscribeLib).string();
    return nullptr;
  }
  if (!impl->BindAll()) {
    *error = "transcribe.cpp is a different version than expected.";
    return nullptr;
  }
  const std::u8string dir = lib_dir.u8string();
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): UTF-8 bytes.
  const auto* dir_utf8 = reinterpret_cast<const char*>(dir.c_str());
  if (const int st = impl->init_backends(dir_utf8); st != TRANSCRIBE_OK) {
    *error = "Speaker detection backends: " + impl->Why(st);
    return nullptr;
  }
  if (const int st = impl->model_load(model.c_str(), nullptr, &impl->model);
      st != TRANSCRIBE_OK) {
    *error = "Could not load " + model + ": " + impl->Why(st);
    return nullptr;
  }
  if (const int st = impl->session_init(impl->model, nullptr, &impl->session);
      st != TRANSCRIBE_OK) {
    *error = "Speaker detection session: " + impl->Why(st);
    return nullptr;
  }
  return std::unique_ptr<Diarizer>(new Diarizer(std::move(impl)));
}

std::optional<std::vector<SpeakerTurn>> Diarizer::Run(
    std::span<const float> pcm, std::string* error) {
  if (pcm.empty() || pcm.size() > INT_MAX) return std::vector<SpeakerTurn>{};
  transcribe_run_params params{};
  impl_->run_params_init(&params);
  params.diarize = TRANSCRIBE_DIARIZE_MODE_ON;
  if (const int st = impl_->run(impl_->session, pcm.data(),
                                static_cast<int>(pcm.size()), &params);
      st != TRANSCRIBE_OK) {
    *error = "Speaker detection failed: " + impl_->Why(st);
    return std::nullopt;
  }
  std::vector<SpeakerTurn> turns;
  const int n = impl_->n_turns(impl_->session);
  for (int i = 0; i < n; ++i) {
    transcribe_speaker_segment s{};
    impl_->turn_init(&s);
    if (impl_->get_turn(impl_->session, i, &s) == TRANSCRIBE_OK &&
        s.speaker_id > 0 && s.t1_ms > s.t0_ms) {
      turns.push_back(
          {.start = s.t0_ms, .end = s.t1_ms, .speaker = s.speaker_id});
    }
  }
  std::ranges::sort(turns, {}, &SpeakerTurn::start);
  return turns;
}

}  // namespace physicscut
