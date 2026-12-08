import QtQuick
import QtTest
import Physicscut

Item {
    id: root
    width: 1000
    height: 260

    property real pos: 0

    Timeline { id: tl }
    TimelineBar {
        id: bar
        width: 1000
        timeline: tl
        position: root.pos
        onSeek: ms => root.pos = ms
    }

    // Same bar with a caption lane (lane row spans y 96..126 inside it).
    Transcriber { id: tr }
    TimelineBar {
        id: withLane
        y: 120
        width: 1000
        timeline: tl
        position: root.pos
        captions: tr.captions
        onSeek: ms => root.pos = ms
    }

    TestCase {
        name: "TimelineBar"
        when: windowShown

        function init() {
            tl.duration = 0;
            tl.duration = 10000;
            root.pos = 0;
            tr.captions.clear();
        }

        function test_laneAddsAndRetimesCaptions() {
            const laneY = 111;
            mouseDoubleClickSequence(withLane, 200, laneY);
            compare(tr.captions.count, 1);
            compare(tr.captions.textAt(2500), "");
            compare(tr.captions.indexAt(3999), 0);  // 2 s long by default

            // Drag the end edge from 4 s to 5 s.
            mousePress(withLane, 397, laneY);
            mouseMove(withLane, 450, laneY);
            mouseMove(withLane, 497, laneY);
            mouseRelease(withLane, 497, laneY);
            compare(tr.captions.indexAt(4999), 0);
            compare(tr.captions.indexAt(5000), -1);

            // Drag the body 1 s later: same length, new place.
            mousePress(withLane, 300, laneY);
            mouseMove(withLane, 350, laneY);
            mouseMove(withLane, 400, laneY);
            mouseRelease(withLane, 400, laneY);
            compare(tr.captions.indexAt(2999), -1);
            compare(tr.captions.indexAt(3000), 0);
            compare(tr.captions.indexAt(5999), 0);

            // A plain click jumps to the caption.
            root.pos = 0;
            mouseClick(withLane, 450, laneY);
            compare(root.pos, 3000);
        }

        function test_laneDeletesCaptions() {
            const laneY = 111;
            // Right-click deletes.
            mouseDoubleClickSequence(withLane, 200, laneY);
            compare(tr.captions.count, 1);
            mouseClick(withLane, 300, laneY, Qt.RightButton);
            compare(tr.captions.count, 0);

            // The x shows on hover, 8 px in from the block's right edge.
            mouseDoubleClickSequence(withLane, 200, laneY);  // block spans x 200..400
            compare(tr.captions.count, 1);
            mouseMove(withLane, 300, laneY);
            mouseMove(withLane, 389, laneY);
            mouseClick(withLane, 389, laneY);
            compare(tr.captions.count, 0);
        }

        function test_holdAndDragMovesClip() {
            verify(tl.split(5000));
            mousePress(bar, 200, 50);
            wait(450);  // past the hold
            mouseMove(bar, 600, 50);
            mouseMove(bar, 950, 50);
            mouseRelease(bar, 950, 50);
            compare(tl.clips.length, 2);
            compare(tl.clips[0].in, 5000);
            compare(tl.clips[1].in, 0);
            // [0, 5s) starts its video over after the first run.
            compare(tl.duration, 20000);
            compare(tl.runs.length, 2);
            verify(tl.undo());
            compare(tl.clips[0].in, 0);
        }

        function test_quickDragScrubsInstead() {
            verify(tl.split(5000));
            mousePress(bar, 200, 50);
            mouseMove(bar, 300, 50);
            mouseMove(bar, 400, 50);
            mouseRelease(bar, 400, 50);
            compare(tl.clips[0].in, 0);
            compare(root.pos, 4000);
        }

        function test_clickSeeks() {
            mouseClick(bar, 500, 50);
            compare(root.pos, 5000);
        }

        function test_doubleClickSplits() {
            mouseDoubleClickSequence(bar, 300, 50);
            compare(tl.clips.length, 2);
            compare(tl.clips[0].end, 3000);
        }

        function test_dragHandleTrimsInOneUndoStep() {
            mousePress(bar, 996, 50);
            mouseMove(bar, 900, 50);
            mouseMove(bar, 800, 50);
            mouseRelease(bar, 800, 50);
            compare(tl.clips[0].end, 8000);
            compare(root.pos, 7999);  // playhead follows the edge
            verify(tl.undo());
            compare(tl.clips[0].end, 10000);
            verify(!tl.canUndo);
        }

        function test_dragSnapsToPlayhead() {
            root.pos = 6000;
            mousePress(bar, 996, 50);
            mouseMove(bar, 604, 50);
            mouseRelease(bar, 604, 50);
            compare(tl.clips[0].end, 6000);
        }

        function test_doubleClickGapRestores() {
            tl.split(3000);
            tl.split(6000);
            tl.remove(1);
            mouseDoubleClickSequence(bar, 450, 50);
            compare(tl.clips.length, 1);
        }

        function test_zoom() {
            // 4x around x 500 (5 s): 2.5 s in view, 5 s stays under the cursor.
            bar.zoomAt(4, 500);
            compare(bar.viewStart, 3750);
            mouseClick(bar, 0, 50);
            compare(root.pos, 3750);
            mouseClick(bar, 800, 50);
            compare(root.pos, 5750);

            mouseWheel(bar, 500, 50, 0, 240, Qt.NoButton, Qt.ControlModifier);
            compare(bar.zoom, 8);
            const from = bar.viewStart;
            mouseWheel(bar, 500, 50, 0, -120);
            compare(bar.viewStart, from + bar.viewMs / 8);

            // The view pages to the playhead when it leaves.
            root.pos = 9000;
            verify(bar.viewStart <= 9000 && 9000 <= bar.viewStart + bar.viewMs);

            bar.toggleZoom();
            compare(bar.zoom, 1);
            compare(bar.viewStart, 0);
            bar.toggleZoom();
            compare(bar.zoom, 8);
            compare(bar.viewStart, 9000 - bar.viewMs / 2);
        }

        function test_zoomedLaneDragUsesViewScale() {
            withLane.zoomAt(2, 0);  // 1000 px = 5 s
            const laneY = 111;
            mouseDoubleClickSequence(withLane, 200, laneY);  // caption at 1 s
            mousePress(withLane, 300, laneY);
            mouseMove(withLane, 350, laneY);
            mouseMove(withLane, 400, laneY);
            mouseRelease(withLane, 400, laneY);
            // 100 px = 0.5 s later: 1.5 s to 3.5 s.
            compare(tr.captions.indexAt(1499), -1);
            compare(tr.captions.indexAt(1500), 0);
            compare(tr.captions.indexAt(3499), 0);
        }

        function test_doubleClickSeamJoins() {
            tl.split(5000);
            mouseDoubleClickSequence(bar, 500, 50);
            compare(tl.clips.length, 1);
        }
    }
}
