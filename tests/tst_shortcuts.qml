import QtQuick
import QtTest
import Physicscut

Item {
    Main {
        id: app
        initialFiles: []

        TestCase {
            name: "Shortcuts"
            when: windowShown

            function init() {
                app.requestActivate();
                tryCompare(app, "active", true);
            }

            function cleanup() {
                app.helpVisible = false;
                app.playbackSpeed = 1.0;
            }

            function test_helpOverlayTogglesWithQuestionMarkAndEscape() {
                compare(app.helpVisible, false);
                keyClick("?");
                compare(app.helpVisible, true);
                keyClick(Qt.Key_Escape);
                compare(app.helpVisible, false);
                keyClick("?");
                compare(app.helpVisible, true);
                keyClick("?");
                compare(app.helpVisible, false);
            }

            function test_playbackSpeedStepsAndClamps() {
                compare(app.playbackSpeed, 1.0);
                app.stepPlaybackSpeed(1);
                compare(app.playbackSpeed, 1.25);
                app.stepPlaybackSpeed(20);
                compare(app.playbackSpeed, 2.0);
                app.stepPlaybackSpeed(-20);
                compare(app.playbackSpeed, 0.25);
            }
        }
    }
}
