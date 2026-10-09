#include "history.h"

namespace {

// Comfortably above both models' own caps, so the order outlives them.
constexpr std::size_t kMaxOrder = 1000;

}  // namespace

void History::setTimeline(Timeline* timeline) {
  if (timeline == timeline_) return;
  if (timeline_ != nullptr) timeline_->disconnect(this);
  timeline_ = timeline;
  if (timeline_ != nullptr) {
    connect(timeline_, &Timeline::recorded, this,
            [this] { OnRecorded(Kind::kTimeline); });
  }
  emit changed();
}

void History::setCaptions(CaptionList* captions) {
  if (captions == captions_) return;
  if (captions_ != nullptr) captions_->disconnect(this);
  captions_ = captions;
  if (captions_ != nullptr) {
    connect(captions_, &CaptionList::recorded, this,
            [this] { OnRecorded(Kind::kCaptions); });
  }
  emit changed();
}

void History::OnRecorded(Kind kind) {
  if (undo_.size() == kMaxOrder) undo_.erase(undo_.begin());
  undo_.push_back(kind);
  redo_.clear();
  // A new step anywhere ends both models' redo; the one that recorded has
  // already dropped its own.
  if (kind == Kind::kTimeline && captions_ != nullptr) captions_->DropRedo();
  if (kind == Kind::kCaptions && timeline_ != nullptr) timeline_->DropRedo();
  emit changed();
}

bool History::Step(Kind kind, bool undo) {
  if (kind == Kind::kTimeline) {
    return timeline_ != nullptr &&
           (undo ? timeline_->undo() : timeline_->redo());
  }
  return captions_ != nullptr && (undo ? captions_->Undo() : captions_->Redo());
}

bool History::undo() {
  // Skip entries whose snapshot a model already dropped at its cap.
  while (!undo_.empty()) {
    const Kind kind = undo_.back();
    undo_.pop_back();
    if (Step(kind, true)) {
      redo_.push_back(kind);
      emit changed();
      return true;
    }
  }
  emit changed();
  return false;
}

bool History::redo() {
  while (!redo_.empty()) {
    const Kind kind = redo_.back();
    redo_.pop_back();
    if (Step(kind, false)) {
      undo_.push_back(kind);
      emit changed();
      return true;
    }
  }
  emit changed();
  return false;
}

void History::clear() {
  undo_.clear();
  redo_.clear();
  emit changed();
}
