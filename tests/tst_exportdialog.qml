import QtQuick
import QtTest
import Physicscut

Item {
    width: 800
    height: 600

    Timeline { id: tl; duration: 10000 }
    Transcriber { id: tr }
    ExportDialog {
        id: dlg
        source: "file:///C:/videos/clip.final.mp4"
        timeline: tl
        audioTracks: 2
        captions: tr.captions
    }

    TestCase {
        name: "ExportDialog"
        when: windowShown

        function test_suggestsOutputNextToSource() {
            dlg.open();
            tryCompare(dlg, "opened", true);
            compare(dlg.output.toString(), "file:///C:/videos/clip.final-cut.mp4");
            dlg.lossless = false;
            compare(dlg.output.toString(), "file:///C:/videos/clip.final-cut.mp4");
            dlg.format = "mkv";
            compare(dlg.output.toString(), "file:///C:/videos/clip.final-cut.mkv");
            dlg.format = "mp4";
            dlg.close();
        }

        function test_localPathPreservesLeadingSlashOnPosix() {
            compare(dlg.localPath("file:///Users/test/clip.mp4"), "/Users/test/clip.mp4");
            compare(dlg.localPath("file:///C:/videos/clip.mp4"), "C:/videos/clip.mp4");
        }
    }
}
