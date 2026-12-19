#include "diarizer.h"

#include <transcribe.h>

#include <algorithm>
#include <climits>

namespace physicscut {

struct Diarizer::Impl {
  transcribe_model* model = nullptr;
  transcribe_session* session = nullptr;

  Impl() = default;
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;
  Impl(Impl&&) = delete;
  Impl& operator=(Impl&&) = delete;
  ~Impl() {
    if (session != nullptr) transcribe_session_free(session);
    if (model != nullptr) transcribe_model_free(model);
  }
};

Diarizer::Diarizer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Diarizer::~Diarizer() = default;

std::unique_ptr<Diarizer> Diarizer::Load(const std::string& model,
                                         std::string* error) {
  auto impl = std::make_unique<Impl>();
  if (const transcribe_status st =
          transcribe_model_load_file(model.c_str(), nullptr, &impl->model);
      st != TRANSCRIBE_OK) {
    *error = "Could not load " + model + ": " + transcribe_status_string(st);
    return nullptr;
  }
  if (const transcribe_status st =
          transcribe_session_init(impl->model, nullptr, &impl->session);
      st != TRANSCRIBE_OK) {
    *error = std::string("Speaker detection session: ") +
             transcribe_status_string(st);
    return nullptr;
  }
  return std::unique_ptr<Diarizer>(new Diarizer(std::move(impl)));
}

std::optional<std::vector<SpeakerTurn>> Diarizer::Run(
    std::span<const float> pcm, std::string* error) {
  if (pcm.empty() || pcm.size() > INT_MAX) return std::vector<SpeakerTurn>{};
  transcribe_run_params params{};
  transcribe_run_params_init(&params);
  params.diarize = TRANSCRIBE_DIARIZE_MODE_ON;
  if (const transcribe_status st = transcribe_run(
          impl_->session, pcm.data(), static_cast<int>(pcm.size()), &params);
      st != TRANSCRIBE_OK) {
    *error = std::string("Speaker detection failed: ") +
             transcribe_status_string(st);
    return std::nullopt;
  }
  std::vector<SpeakerTurn> turns;
  const int n = transcribe_n_speaker_segments(impl_->session);
  for (int i = 0; i < n; ++i) {
    transcribe_speaker_segment s{};
    transcribe_speaker_segment_init(&s);
    if (transcribe_get_speaker_segment(impl_->session, i, &s) ==
            TRANSCRIBE_OK &&
        s.speaker_id > 0 && s.t1_ms > s.t0_ms) {
      turns.push_back(
          {.start = s.t0_ms, .end = s.t1_ms, .speaker = s.speaker_id});
    }
  }
  std::ranges::sort(turns, {}, &SpeakerTurn::start);
  return turns;
}

}  // namespace physicscut
