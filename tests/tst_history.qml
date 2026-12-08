import QtQuick
import QtTest
import Physicscut

Item {
    Timeline { id: tl }
    Transcriber { id: tr }
    History { id: history; timeline: tl; captions: tr.captions }

    TestCase {
        name: "History"

        function init() {
            tl.duration = 0;
            tl.duration = 10000;
            tr.captions.clear();
            history.clear();
        }

        function test_undoesCutsAndCaptionsInOrder() {
            verify(tl.split(5000));                              // 1: cut
            compare(tr.captions.insertAt(1000, 10000), 0);       // 2: caption
            // A drag: first move records, later moves join that step.
            verify(tr.captions.retime(0, 1000, 2500, 10000, true));
            verify(tr.captions.retime(0, 1000, 2800, 10000, false));
            tr.captions.setText(0, "hello");                     // 4: text
            compare(tr.captions.textAt(1500), "hello");

            verify(history.undo());                              // text
            compare(tr.captions.textAt(1500), "");
            verify(history.undo());                              // whole drag
            compare(tr.captions.indexAt(2900), 0);               // back to 1..3 s
            verify(history.undo());                              // caption
            compare(tr.captions.count, 0);
            verify(history.undo());                              // cut
            compare(tl.clips.length, 1);
            verify(!history.canUndo);

            verify(history.redo());
            compare(tl.clips.length, 2);
            verify(history.redo());
            compare(tr.captions.count, 1);
            verify(history.canRedo);

            // A new edit drops what's left to redo, in both models.
            verify(tl.split(7000));
            verify(!history.canRedo);
            verify(!history.redo());
            compare(tr.captions.textAt(1500), "");
        }

        function test_removeUndoes() {
            tr.captions.insertAt(1000, 10000);
            tr.captions.insertAt(4000, 10000);
            tr.captions.remove(0);
            compare(tr.captions.count, 1);
            verify(history.undo());
            compare(tr.captions.count, 2);
            compare(tr.captions.indexAt(1500), 0);
        }

        function test_splitUndoes() {
            tr.captions.insertAt(1000, 10000);
            tr.captions.setText(0, "Hello world again");
            verify(tr.captions.split(0, 2000, 5));
            compare(tr.captions.count, 2);
            compare(tr.captions.textAt(1500), "Hello");
            compare(tr.captions.textAt(2500), "world again");
            verify(history.undo());
            compare(tr.captions.count, 1);
            compare(tr.captions.textAt(1500), "Hello world again");
        }

        function test_clearForgetsEverything() {
            tl.split(5000);
            tr.captions.insertAt(1000, 10000);
            tr.captions.clear();
            history.clear();
            verify(!history.canUndo);
            verify(!history.undo());
        }
    }
}
