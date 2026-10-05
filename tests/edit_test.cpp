#include "edit.h"

#include <cstdlib>
#include <iostream>
#include <vector>

using pbsub::Edge;
using pbsub::Edit;
using pbsub::Range;

namespace {

int failures = 0;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

void Check(bool ok, const char* what, int line) {
  if (!ok) {
    std::cerr << "edit_test.cpp:" << line << ": FAILED " << what << '\n';
    ++failures;
  }
}
// Macro so the failure line names the expression.
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define CHECK(x) Check((x), #x, __LINE__)

using Clips = std::vector<Range>;

void SplitAndRemove() {
  Edit e(10'000);
  CHECK(e.clips() == (Clips{{0, 10'000}}));
  CHECK(e.Split(4'000));
  CHECK(e.clips() == (Clips{{0, 4'000}, {4'000, 10'000}}));
  CHECK(!e.Split(4'050));  // too close to an edge
  CHECK(!e.Split(4'000));  // already an edge
  CHECK(e.Remove(0));
  CHECK(e.clips() == (Clips{{4'000, 10'000}}));
  CHECK(e.KeptDuration() == 6'000);
  CHECK(!e.Remove(5));
}

void TrimClampsToNeighbours() {
  Edit e(10'000);
  CHECK(e.Split(5'000));
  CHECK(e.Trim(0, Edge::kEnd, 3'000));
  CHECK(e.clips() == (Clips{{0, 3'000}, {5'000, 10'000}}));
  CHECK(e.Trim(1, Edge::kStart, 1'000));  // stops at the previous clip
  CHECK(e.clips() == (Clips{{0, 3'000}, {3'000, 10'000}}));
  CHECK(e.Trim(1, Edge::kStart, 9'990));  // keeps the minimum length
  CHECK(e.clips()[1].start == 10'000 - Edit::kMinClip);
  CHECK(!e.Trim(1, Edge::kStart, 9'990));  // no-op
  CHECK(e.Trim(0, Edge::kEnd, 20'000));    // stops at the next clip
  CHECK(e.clips()[0].end == e.clips()[1].start);
}

void FillGapAndJoin() {
  Edit e(10'000);
  CHECK(e.Split(3'000));
  CHECK(e.Split(6'000));
  CHECK(e.Remove(1));
  CHECK(e.clips() == (Clips{{0, 3'000}, {6'000, 10'000}}));
  CHECK(e.FillGap(4'500));
  CHECK(e.clips() == (Clips{{0, 10'000}}));

  CHECK(e.Split(5'000));
  CHECK(e.FillGap(5'000));  // seam between touching clips
  CHECK(e.clips() == (Clips{{0, 10'000}}));
  CHECK(!e.FillGap(2'000));  // inside a clip, not a seam

  CHECK(e.Trim(0, Edge::kStart, 2'000));
  CHECK(e.FillGap(500));  // leading gap
  CHECK(e.clips() == (Clips{{0, 10'000}}));

  Edit empty(10'000);
  CHECK(empty.Remove(0));
  CHECK(empty.FillGap(1));
  CHECK(empty.clips() == (Clips{{0, 10'000}}));
}

void UndoRedo() {
  Edit e(10'000);
  CHECK(!e.CanUndo());
  CHECK(e.Split(5'000));
  CHECK(e.Remove(0));
  CHECK(e.Undo());
  CHECK(e.clips() == (Clips{{0, 5'000}, {5'000, 10'000}}));
  CHECK(e.Undo());
  CHECK(e.clips() == (Clips{{0, 10'000}}));
  CHECK(!e.Undo());
  CHECK(e.Redo());
  CHECK(e.Redo());
  CHECK(e.clips() == (Clips{{5'000, 10'000}}));
  CHECK(e.Undo());
  CHECK(e.Split(2'000));  // new edit clears redo
  CHECK(!e.CanRedo());

  // A drag records once, then moves without new undo steps.
  Edit d(10'000);
  CHECK(d.Trim(0, Edge::kEnd, 9'000, true));
  CHECK(d.Trim(0, Edge::kEnd, 8'000, false));
  CHECK(d.Trim(0, Edge::kEnd, 7'000, false));
  CHECK(d.Undo());
  CHECK(d.clips() == (Clips{{0, 10'000}}));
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

}  // namespace

int main() {
  SplitAndRemove();
  TrimClampsToNeighbours();
  FillGapAndJoin();
  UndoRedo();
  Queries();
  if (failures != 0) return EXIT_FAILURE;
  std::cout << "edit_test: ok\n";
  return EXIT_SUCCESS;
}
