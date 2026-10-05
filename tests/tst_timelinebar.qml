import QtQuick
import QtTest
import Pbsub

Item {
    id: root
    width: 1000
    height: 80

    property real pos: 0

    Timeline { id: tl }
    TimelineBar {
        id: bar
        width: 1000
        height: 64
        timeline: tl
        position: root.pos
        onSeek: ms => root.pos = ms
    }

    TestCase {
        name: "TimelineBar"
        when: windowShown

        function init() {
            tl.duration = 0;
            tl.duration = 10000;
            root.pos = 0;
        }

        function test_clickSeeks() {
            mouseClick(bar, 500, 30);
            compare(root.pos, 5000);
        }

        function test_doubleClickSplits() {
            mouseDoubleClickSequence(bar, 300, 30);
            compare(tl.clips.length, 2);
            compare(tl.clips[0].end, 3000);
        }

        function test_dragHandleTrimsInOneUndoStep() {
            mousePress(bar, 996, 30);
            mouseMove(bar, 900, 30);
            mouseMove(bar, 800, 30);
            mouseRelease(bar, 800, 30);
            compare(tl.clips[0].end, 8000);
            compare(root.pos, 7999);  // playhead follows the edge
            verify(tl.undo());
            compare(tl.clips[0].end, 10000);
            verify(!tl.canUndo);
        }

        function test_dragSnapsToPlayhead() {
            root.pos = 6000;
            mousePress(bar, 996, 30);
            mouseMove(bar, 604, 30);
            mouseRelease(bar, 604, 30);
            compare(tl.clips[0].end, 6000);
        }

        function test_doubleClickGapRestores() {
            tl.split(3000);
            tl.split(6000);
            tl.remove(1);
            mouseDoubleClickSequence(bar, 450, 30);
            compare(tl.clips.length, 1);
        }

        function test_doubleClickSeamJoins() {
            tl.split(5000);
            mouseDoubleClickSequence(bar, 500, 30);
            compare(tl.clips.length, 1);
        }
    }
}
