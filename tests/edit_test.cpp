#include "edit.h"

#include <vector>

#include "check.h"
#include "undo.h"

using physicscut::Edge;
using physicscut::Edit;
using physicscut::Range;

namespace {

using Clips = std::vector<Range>;

void SplitAndRemove() {
  Edit e(10'000);
  CHECK(e.Spans() == (Clips{{0, 10'000}}));
  CHECK(e.Split(4'000));
  CHECK(e.Spans() == (Clips{{0, 4'000}, {4'000, 10'000}}));
  CHECK(!e.Split(4'050));  // too close to an edge
  CHECK(!e.Split(4'000));  // already an edge
  CHECK(e.Remove(0));
  CHECK(e.Spans() == (Clips{{4'000, 10'000}}));
  CHECK(e.KeptDuration() == 6'000);
  CHECK(!e.Remove(5));
}

void TrimClampsToNeighbours() {
  Edit e(10'000);
  CHECK(e.Split(5'000));
  CHECK(e.Trim(0, Edge::kEnd, 3'000));
  CHECK(e.Spans() == (Clips{{0, 3'000}, {5'000, 10'000}}));
  CHECK(e.Trim(1, Edge::kStart, 1'000));  // stops at the previous clip
  CHECK(e.Spans() == (Clips{{0, 3'000}, {3'000, 10'000}}));
  CHECK(e.Trim(1, Edge::kStart, 9'990));  // keeps the minimum length
  CHECK(e.Spans()[1].start == 10'000 - Edit::kMinClip);
  CHECK(!e.Trim(1, Edge::kStart, 9'990));  // no-op
  CHECK(e.Trim(0, Edge::kEnd, 20'000));    // stops at the next clip
  CHECK(e.Spans()[0].end == e.Spans()[1].start);
}

void FillGapAndJoin() {
  Edit e(10'000);
  CHECK(e.Split(3'000));
  CHECK(e.Split(6'000));
  CHECK(e.Remove(1));
  CHECK(e.Spans() == (Clips{{0, 3'000}, {6'000, 10'000}}));
  CHECK(e.FillGap(4'500));
  CHECK(e.Spans() == (Clips{{0, 10'000}}));

  CHECK(e.Split(5'000));
  CHECK(e.FillGap(5'000));  // seam between touching clips
  CHECK(e.Spans() == (Clips{{0, 10'000}}));
  CHECK(!e.FillGap(2'000));  // inside a clip, not a seam

  CHECK(e.Trim(0, Edge::kStart, 2'000));
  CHECK(e.FillGap(500));  // leading gap
  CHECK(e.Spans() == (Clips{{0, 10'000}}));

  Edit one(10'000);
  CHECK(one.Remove(0));  // the last clip too: the edit is empty
  CHECK(one.clips().empty() && one.duration() == 0 && one.KeptDuration() == 0);
  CHECK(!one.ClipAt(0) && one.NextPlayable(0) == 0 && !one.RunAt(0));
  CHECK(one.Undo());
  CHECK(one.Spans() == (Clips{{0, 10'000}}));
}

void UndoRedo() {
  Edit e(10'000);
  CHECK(!e.CanUndo());
  CHECK(e.Split(5'000));
  CHECK(e.Remove(0));
  CHECK(e.Undo());
  CHECK(e.Spans() == (Clips{{0, 5'000}, {5'000, 10'000}}));
  CHECK(e.Undo());
  CHECK(e.Spans() == (Clips{{0, 10'000}}));
  CHECK(!e.Undo());
  CHECK(e.Redo());
  CHECK(e.Redo());
  CHECK(e.Spans() == (Clips{{5'000, 10'000}}));
  CHECK(e.Undo());
  CHECK(e.Split(2'000));  // new edit clears redo
  CHECK(!e.CanRedo());

  // A drag records once, then moves without new undo steps.
  Edit d(10'000);
  CHECK(d.Trim(0, Edge::kEnd, 9'000, true));
  CHECK(d.Trim(0, Edge::kEnd, 8'000, false));
  CHECK(d.Trim(0, Edge::kEnd, 7'000, false));
  CHECK(d.Undo());
  CHECK(d.Spans() == (Clips{{0, 10'000}}));
  CHECK(!d.CanUndo());
}

void Queries() {
  Edit e(10'000);
  CHECK(e.Split(3'000));
  CHECK(e.Split(6'000));
  CHECK(e.Remove(1));  // keep [0,3000) and [6000,10000)
  CHECK(e.ClipAt(2'999) == 0U);
  CHECK(!e.ClipAt(3'000));
  CHECK(e.ClipAt(6'000) == 1U);
  CHECK(e.NextPlayable(1'000) == 1'000);
  CHECK(e.NextPlayable(4'000) == 6'000);
  CHECK(e.EdgeBefore(6'000) == 3'000);
  CHECK(e.EdgeAfter(3'000) == 6'000);
  CHECK(e.EdgeAfter(9'000) == 10'000);
  CHECK(e.ToOutput(1'000) == 1'000);
  CHECK(e.ToOutput(7'000) == 4'000);
  CHECK(!e.ToOutput(4'000));
  CHECK(e.Remove(1));
  CHECK(e.NextPlayable(5'000) == 10'000);
}

using physicscut::Clip;

void MultipleVideos() {
  Edit e(10'000);
  // After the clip under 4 s, which is the only one: at the end.
  CHECK(e.AddSource(5'000, 4'000) == 1);
  CHECK(e.clips() == (std::vector<Clip>{{0, 0, 10'000}, {1, 0, 5'000}}));
  CHECK(e.duration() == 15'000);
  CHECK(e.Spans() == (Clips{{0, 10'000}, {10'000, 15'000}}));
  CHECK(e.KeptDuration() == 15'000);
  CHECK(e.RunAt(12'000) == 1U);
  CHECK(e.TrackOf(1, 1'000) == 11'000);

  // Cut footage stays on the track, so the second video doesn't move.
  CHECK(e.Trim(0, Edge::kEnd, 6'000));
  CHECK(e.Spans() == (Clips{{0, 6'000}, {10'000, 15'000}}));
  CHECK(e.NextPlayable(7'000) == 10'000);
  CHECK(e.ToOutput(11'000) == 7'000);
  CHECK(e.FillGap(8'000));
  CHECK(e.Spans() == (Clips{{0, 10'000}, {10'000, 15'000}}));
  CHECK(!e.FillGap(10'000));  // seam between two videos: nothing to join

  // Moving the second video first lays it out first.
  CHECK(e.Move(1, 0));
  CHECK(e.clips() == (std::vector<Clip>{{1, 0, 5'000}, {0, 0, 10'000}}));
  CHECK(e.Spans() == (Clips{{0, 5'000}, {5'000, 15'000}}));
  CHECK(e.Undo());
  CHECK(e.clips()[0].source == 0);

  // A video in the middle of a run starts it over after itself.
  CHECK(e.Split(4'000));
  CHECK(e.Move(2, 1));  // A[0,4) B A[4,10)
  CHECK(e.Spans() == (Clips{{0, 4'000}, {10'000, 15'000}, {19'000, 25'000}}));
  CHECK(e.duration() == 25'000);
  // A trim back to the video's start moves nothing else.
  CHECK(e.Trim(2, Edge::kStart, 15'000));
  CHECK(e.clips()[2].in == 0);
  CHECK(e.Spans()[1] == (Range{10'000, 15'000}));
}

void Merging() {
  CHECK(
      physicscut::MergeTouching({{0, 0, 3}, {0, 3, 5}, {1, 5, 6}, {0, 5, 9}}) ==
      (std::vector<Clip>{{0, 0, 5}, {1, 5, 6}, {0, 5, 9}}));
}

void Snapshots() {
  physicscut::UndoStack<int> u;
  CHECK(!u.CanUndo());
  u.Record(1);  // 1 -> 2
  u.Record(2);  // 2 -> 3
  CHECK(u.Undo(3) == 2);
  CHECK(u.Undo(2) == 1);
  CHECK(!u.Undo(1));
  CHECK(u.Redo(1) == 2);
  u.Record(2);  // a new edit drops what's left to redo
  CHECK(!u.CanRedo());
  CHECK(u.Undo(9) == 2);
  u.ClearRedo();
  CHECK(!u.CanRedo());
  for (int i = 0; i < 300; ++i) u.Record(i);  // capped, oldest dropped
  std::size_t n = 0;
  for (auto cur = u.Undo(0); cur; cur = u.Undo(*cur)) ++n;
  CHECK(n == physicscut::UndoStack<int>::kMax);
}

}  // namespace

int main() {
  SplitAndRemove();
  TrimClampsToNeighbours();
  FillGapAndJoin();
  UndoRedo();
  Queries();
  MultipleVideos();
  Merging();
  Snapshots();
  return check::Finish("edit_test");
}
