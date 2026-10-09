import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMultimedia

ApplicationWindow {
    id: win

    required property url initialFile
    readonly property bool loaded: player.source.toString() !== ""

    width: 1280
    height: 800
    minimumWidth: 640
    minimumHeight: 420
    visible: true
    title: loaded ? fileName(player.source) + " - pbsub" : "pbsub"
    color: Theme.canvas
    font.family: Theme.sans
    font.pixelSize: 14

    function fileName(u) {
        const s = decodeURIComponent(u.toString());
        return s.slice(s.lastIndexOf("/") + 1);
    }
    function fmt(ms) {
        const t = Math.max(0, Math.round(ms / 10));
        const cs = t % 100, s = Math.floor(t / 100) % 60, m = Math.floor(t / 6000);
        return m + ":" + String(s).padStart(2, "0") + "." + String(cs).padStart(2, "0");
    }
    function open(u) {
        errorBar.text = "";
        timeline.duration = 0;
        transcriber.captions.clear();
        player.source = u;
        player.pause();
    }
    function togglePlay() {
        if (player.playing) {
            player.pause();
            return;
        }
        let p = timeline.nextPlayable(player.position);
        if (p >= timeline.duration) p = timeline.nextPlayable(0);
        if (p !== player.position) player.position = p;
        player.play();
    }
    function removeOrRestore() {
        const i = timeline.clipAt(player.position);
        if (i >= 0) timeline.remove(i);
        else timeline.fillGap(player.position);
    }
    function trimToPlayhead(start) {
        timeline.trim(timeline.clipAt(player.position), start, player.position, true);
    }
    function seekBy(ms) {
        player.position = Math.min(Math.max(0, player.position + ms), player.duration);
    }

    Component.onCompleted: if (initialFile.toString() !== "") open(initialFile)

    MediaPlayer {
        id: player
        videoOutput: video
        audioOutput: AudioOutput {}
        onErrorOccurred: (error, message) => errorBar.text = message
        onDurationChanged: timeline.duration = duration
        // ponytail: skips cuts at position-update granularity, so a frame or two
        // of a cut can leak into preview. Export is unaffected.
        onPositionChanged: {
            if (!playing) return;
            const next = timeline.nextPlayable(position);
            if (next >= timeline.duration) pause();
            else if (next !== position) position = next;
        }
    }

    Timeline { id: timeline }
    Transcriber { id: transcriber }

    FileDialog {
        id: openDialog
        title: "Open video"
        nameFilters: ["Video (*.mp4 *.mkv *.mov *.webm *.avi *.m4v *.ts)", "All files (*)"]
        onAccepted: win.open(selectedFile)
    }

    ExportDialog {
        id: exportDialog
        source: player.source
        timeline: timeline
        audioTracks: player.audioTracks.length
        captions: transcriber.captions
    }

    Shortcut { sequence: "Ctrl+O"; onActivated: openDialog.open() }
    Shortcut { sequence: "Ctrl+S"; enabled: win.loaded; onActivated: exportDialog.open() }
    Shortcut { sequence: "Space"; enabled: win.loaded; onActivated: win.togglePlay() }
    Shortcut { sequence: "Left"; enabled: win.loaded; onActivated: win.seekBy(-1000) }
    Shortcut { sequence: "Right"; enabled: win.loaded; onActivated: win.seekBy(1000) }
    Shortcut { sequence: "Shift+Left"; enabled: win.loaded; onActivated: win.seekBy(-5000) }
    Shortcut { sequence: "Shift+Right"; enabled: win.loaded; onActivated: win.seekBy(5000) }
    Shortcut { sequence: "Alt+Left"; enabled: win.loaded; onActivated: win.seekBy(-200) }
    Shortcut { sequence: "Alt+Right"; enabled: win.loaded; onActivated: win.seekBy(200) }
    Shortcut { sequence: "["; enabled: win.loaded; onActivated: player.position = timeline.edgeBefore(player.position) }
    Shortcut { sequence: "]"; enabled: win.loaded; onActivated: player.position = timeline.edgeAfter(player.position) }
    Shortcut { sequence: "S"; enabled: win.loaded; onActivated: timeline.split(player.position) }
    Shortcut { sequences: ["X", StandardKey.Delete]; enabled: win.loaded; onActivated: win.removeOrRestore() }
    Shortcut { sequence: "I"; enabled: win.loaded; onActivated: win.trimToPlayhead(true) }
    Shortcut { sequence: "O"; enabled: win.loaded; onActivated: win.trimToPlayhead(false) }
    Shortcut { sequences: [StandardKey.Undo]; enabled: timeline.canUndo; onActivated: timeline.undo() }
    Shortcut { sequences: ["Ctrl+Y", "Ctrl+Shift+Z"]; enabled: timeline.canRedo; onActivated: timeline.redo() }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.gap
        spacing: Theme.gap

        RowLayout {
            spacing: Theme.gap
            Layout.fillWidth: true

            Label {
                text: win.loaded ? win.fileName(player.source) : "No video open"
                color: win.loaded ? Theme.text : Theme.muted
                font.pixelSize: 15
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
            Select {
                id: trackBox
                visible: player.audioTracks.length > 1
                model: player.audioTracks.map((t, i) => {
                    const title = t.stringValue(MediaMetaData.Title);
                    return "Audio " + (i + 1) + (title ? ": " + title : "");
                })
                currentIndex: player.activeAudioTrack
                onActivated: index => player.activeAudioTrack = index
                Layout.preferredWidth: 160
            }
            Btn { text: "Open"; onClicked: openDialog.open() }
            Btn { text: "Export"; primary: true; enabled: win.loaded; onClicked: exportDialog.open() }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.gap

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.radius
                color: Theme.stage
                clip: true

                VideoOutput {
                    id: video
                    anchors.fill: parent
                }
                Label {
                    id: overlay
                    readonly property rect area: video.contentRect
                    readonly property string line: transcriber.captions.revision >= 0
                                                   ? transcriber.captions.textAt(player.position) : ""
                    readonly property int speaker: transcriber.captions.revision >= 0
                                                   ? transcriber.captions.speakerAt(player.position) : 0
                    function esc(s) { return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;"); }
                    textFormat: Text.StyledText
                    text: line === "" ? "" : speaker > 0
                          ? "<font color=\"" + Theme.speaker(Theme.speakerOnDark, speaker) + "\">"
                            + esc(transcriber.captions.speakers[speaker - 1] || "") + "</font> " + esc(line)
                          : esc(line)
                    visible: line !== ""
                    width: Math.min(implicitWidth, area.width * 0.9)
                    x: area.x + (area.width - width) / 2
                    y: area.y + area.height * 0.94 - height
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    color: "#FFFFFF"
                    font.pixelSize: Math.max(14, area.height * 0.045)
                    font.weight: Font.DemiBold
                    padding: font.pixelSize * 0.3
                    background: Rectangle { color: "#B3000000"; radius: 4 }
                }
                Column {
                    anchors.centerIn: parent
                    spacing: 6
                    visible: !win.loaded
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Drop a video here"
                        color: "#EDEDEB"
                        font.pixelSize: 18
                    }
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "or press Ctrl+O"
                        color: Theme.muted
                        font.family: Theme.mono
                        font.pixelSize: 12
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: win.loaded
                    onClicked: win.togglePlay()
                }
                DropArea {
                    anchors.fill: parent
                    onDropped: drop => { if (drop.hasUrls) win.open(drop.urls[0]); }
                }
            }

            CaptionsPanel {
                Layout.fillHeight: true
                Layout.preferredWidth: 340
                visible: win.loaded
                transcriber: transcriber
                source: player.source
                trackCount: player.audioTracks.length
                position: player.position
                onSeek: ms => player.position = ms
            }
        }

        TimelineBar {
            Layout.fillWidth: true
            enabled: win.loaded
            timeline: timeline
            position: player.position
            onSeek: ms => player.position = ms
        }

        RowLayout {
            spacing: Theme.gap
            Layout.fillWidth: true
            enabled: win.loaded

            Btn {
                text: player.playing ? "Pause" : "Play"
                Layout.preferredWidth: 72
                onClicked: win.togglePlay()
            }
            Label {
                text: win.fmt(player.position) + " / " + win.fmt(player.duration)
                color: Theme.muted
                font.family: Theme.mono
                font.pixelSize: 12
            }
            Item { Layout.fillWidth: true }
            Label {
                text: "Keeping " + win.fmt(timeline.keptDuration)
                color: Theme.muted
                font.family: Theme.mono
                font.pixelSize: 12
            }
            Btn { text: "Undo"; enabled: timeline.canUndo; onClicked: timeline.undo() }
            Btn { text: "Redo"; enabled: timeline.canRedo; onClicked: timeline.redo() }
        }

        Label {
            id: errorBar
            visible: text !== ""
            Layout.fillWidth: true
            padding: 8
            color: Theme.errorText
            wrapMode: Text.Wrap
            background: Rectangle { color: Theme.errorBg; radius: Theme.radius }
        }
    }
}
