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
        player.source = u;
        player.pause();
    }
    function seekBy(ms) {
        player.position = Math.min(Math.max(0, player.position + ms), player.duration);
    }

    Component.onCompleted: if (initialFile.toString() !== "") open(initialFile)

    component Btn: Button {
        id: b
        property bool primary: false
        focusPolicy: Qt.NoFocus
        padding: 8
        horizontalPadding: 14
        font.pixelSize: 13
        contentItem: Text {
            text: b.text
            font: b.font
            color: b.primary ? "#FFFFFF" : Theme.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            opacity: b.enabled ? 1 : 0.4
        }
        background: Rectangle {
            radius: Theme.radius
            color: b.primary ? (b.hovered ? Theme.inkHover : Theme.ink) : (b.hovered ? Theme.canvas : Theme.surface)
            border.width: b.primary ? 0 : 1
            border.color: Theme.border
        }
        scale: b.down ? 0.98 : 1
    }

    MediaPlayer {
        id: player
        videoOutput: video
        audioOutput: AudioOutput {}
        onErrorOccurred: (error, message) => errorBar.text = message
    }

    FileDialog {
        id: openDialog
        title: "Open video"
        nameFilters: ["Video (*.mp4 *.mkv *.mov *.webm *.avi *.m4v *.ts)", "All files (*)"]
        onAccepted: win.open(selectedFile)
    }

    Shortcut { sequence: "Ctrl+O"; onActivated: openDialog.open() }
    Shortcut { sequence: "Space"; enabled: win.loaded; onActivated: player.playing ? player.pause() : player.play() }
    Shortcut { sequence: "Left"; enabled: win.loaded; onActivated: win.seekBy(-1000) }
    Shortcut { sequence: "Right"; enabled: win.loaded; onActivated: win.seekBy(1000) }
    Shortcut { sequence: "Shift+Left"; enabled: win.loaded; onActivated: win.seekBy(-5000) }
    Shortcut { sequence: "Shift+Right"; enabled: win.loaded; onActivated: win.seekBy(5000) }
    Shortcut { sequence: "Alt+Left"; enabled: win.loaded; onActivated: win.seekBy(-200) }
    Shortcut { sequence: "Alt+Right"; enabled: win.loaded; onActivated: win.seekBy(200) }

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
            ComboBox {
                id: trackBox
                visible: player.audioTracks.length > 1
                focusPolicy: Qt.NoFocus
                model: player.audioTracks.map((t, i) => {
                    const title = t.stringValue(MediaMetaData.Title);
                    return "Audio " + (i + 1) + (title ? ": " + title : "");
                })
                currentIndex: player.activeAudioTrack
                onActivated: index => player.activeAudioTrack = index
                Layout.preferredWidth: 160
                font.pixelSize: 13
                contentItem: Text {
                    leftPadding: 12
                    text: trackBox.displayText
                    font: trackBox.font
                    color: Theme.text
                    verticalAlignment: Text.AlignVCenter
                }
                indicator: Text {
                    x: trackBox.width - width - 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: "▾"
                    color: Theme.muted
                }
                background: Rectangle {
                    implicitHeight: 34
                    radius: Theme.radius
                    color: trackBox.hovered ? Theme.canvas : Theme.surface
                    border.color: Theme.border
                }
            }
            Btn { text: "Open"; primary: true; onClicked: openDialog.open() }
        }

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
                onClicked: player.playing ? player.pause() : player.play()
            }
            DropArea {
                anchors.fill: parent
                onDropped: drop => { if (drop.hasUrls) win.open(drop.urls[0]); }
            }
        }

        RowLayout {
            spacing: Theme.gap
            Layout.fillWidth: true
            enabled: win.loaded

            Btn {
                text: player.playing ? "Pause" : "Play"
                Layout.preferredWidth: 72
                onClicked: player.playing ? player.pause() : player.play()
            }
            Label {
                text: win.fmt(player.position) + " / " + win.fmt(player.duration)
                color: Theme.muted
                font.family: Theme.mono
                font.pixelSize: 12
            }
            Slider {
                id: seek
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                from: 0
                to: Math.max(1, player.duration)
                onMoved: player.position = value
                background: Rectangle {
                    x: seek.leftPadding
                    y: seek.topPadding + seek.availableHeight / 2 - height / 2
                    width: seek.availableWidth
                    height: 4
                    radius: 2
                    color: Theme.border
                    Rectangle {
                        width: seek.visualPosition * parent.width
                        height: parent.height
                        radius: 2
                        color: Theme.ink
                    }
                }
                handle: Rectangle {
                    x: seek.leftPadding + seek.visualPosition * (seek.availableWidth - width)
                    y: seek.topPadding + seek.availableHeight / 2 - height / 2
                    width: 12
                    height: 12
                    radius: 6
                    color: Theme.surface
                    border.color: Theme.ink
                    border.width: 2
                }
                Binding on value {
                    when: !seek.pressed
                    value: player.position
                }
            }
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
