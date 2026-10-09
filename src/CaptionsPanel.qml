pragma ComponentBehavior: Bound
import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Pbsub

// Model / track / language pickers, transcribe button, editable caption list.
Rectangle {
    id: panel

    required property Transcriber transcriber
    required property url source
    required property int trackCount
    required property real position
    signal seek(real ms)

    readonly property var model: modelBox.currentIndex >= 0 ? transcriber.models[modelBox.currentIndex] ?? null : null
    readonly property bool whisper: model !== null && model.engine === "Whisper"
    readonly property var languages: [
        ["auto", "Detect language"], ["en", "English"], ["es", "Spanish"], ["fr", "French"],
        ["de", "German"], ["it", "Italian"], ["pt", "Portuguese"], ["nl", "Dutch"],
        ["pl", "Polish"], ["ru", "Russian"], ["uk", "Ukrainian"], ["tr", "Turkish"],
        ["ar", "Arabic"], ["hi", "Hindi"], ["ja", "Japanese"], ["ko", "Korean"],
        ["zh", "Chinese"], ["vi", "Vietnamese"], ["id", "Indonesian"]
    ]

    function fmt(ms) {
        const t = Math.max(0, Math.floor(ms / 100));
        const s = Math.floor(t / 10) % 60, m = Math.floor(t / 600);
        return m + ":" + String(s).padStart(2, "0") + "." + (t % 10);
    }
    function transcribe() {
        if (!model) return;
        transcriber.start(source, model.path, trackBox.visible ? trackBox.currentIndex - 1 : 0,
                          trackCount, whisper ? languages[langBox.currentIndex][0] : "auto",
                          whisper && translate.checked,
                          transcriber.canDiarize && speakersBox.checked);
    }

    color: Theme.surface
    radius: 8
    border.color: Theme.border
    implicitWidth: 340

    Settings {
        id: prefs
        category: "captions"
        property string model
        property int track: 0
        property string language: "auto"
        property bool translate: false
        property bool diarize: true
    }

    FolderDialog {
        id: folderDialog
        title: "Models folder"
        onAccepted: panel.transcriber.modelsDir = decodeURIComponent(selectedFolder.toString().replace(/^file:\/{3}/, ""))
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10

        Label {
            text: "Captions"
            color: Theme.text
            font.pixelSize: 15
            font.weight: Font.DemiBold
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Select {
                id: modelBox
                Layout.fillWidth: true
                visible: panel.transcriber.models.length > 0
                enabled: !panel.transcriber.busy
                model: panel.transcriber.models.map(m => m.name + "  ·  " + m.engine)
                onActivated: index => prefs.model = panel.transcriber.models[index].path
                Component.onCompleted: {
                    const i = panel.transcriber.models.findIndex(m => m.path === prefs.model);
                    currentIndex = i >= 0 ? i : 0;
                }
            }
            Btn {
                text: "Folder"
                enabled: !panel.transcriber.busy
                onClicked: folderDialog.open()
                Layout.fillWidth: panel.transcriber.models.length === 0
            }
        }
        Label {
            visible: panel.transcriber.models.length === 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.muted
            text: "No speech models found in " + panel.transcriber.modelsDir + ". Add Whisper or Parakeet GGML files (.bin) there."
        }

        Select {
            id: trackBox
            Layout.fillWidth: true
            visible: panel.trackCount > 1
            enabled: !panel.transcriber.busy
            model: ["All tracks mixed"].concat(Array.from({ length: panel.trackCount }, (_, i) => "Audio " + (i + 1)))
            currentIndex: Math.min(prefs.track + 1, panel.trackCount)
            onActivated: index => prefs.track = index - 1
        }

        Select {
            id: langBox
            Layout.fillWidth: true
            visible: panel.whisper
            enabled: !panel.transcriber.busy
            model: panel.languages.map(l => l[1])
            currentIndex: Math.max(0, panel.languages.findIndex(l => l[0] === prefs.language))
            onActivated: index => prefs.language = panel.languages[index][0]
        }

        Check {
            id: translate
            visible: panel.whisper
            enabled: !panel.transcriber.busy
            text: "Translate to English"
            checked: prefs.translate
            onToggled: prefs.translate = checked
        }

        Check {
            id: speakersBox
            visible: panel.transcriber.canDiarize
            enabled: !panel.transcriber.busy
            text: "Tell speakers apart"
            checked: prefs.diarize
            onToggled: prefs.diarize = checked
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Btn {
                text: panel.transcriber.busy ? "Cancel" : "Transcribe"
                primary: !panel.transcriber.busy
                enabled: panel.transcriber.busy || (panel.model !== null && panel.source.toString() !== "")
                onClicked: panel.transcriber.busy ? panel.transcriber.cancel() : panel.transcribe()
            }
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                color: Theme.muted
                font.family: Theme.mono
                font.pixelSize: 12
                text: panel.transcriber.status + (panel.transcriber.busy && panel.transcriber.progress > 0
                      ? " " + Math.round(panel.transcriber.progress * 100) + "%" : "")
            }
        }

        Label {
            visible: panel.transcriber.error !== ""
            Layout.fillWidth: true
            text: panel.transcriber.error
            wrapMode: Text.Wrap
            color: Theme.errorText
            font.pixelSize: 12
            padding: 8
            background: Rectangle { color: Theme.errorBg; radius: Theme.radius }
        }

        // Rename speakers; names flow into the list, overlay and export.
        Repeater {
            model: panel.transcriber.captions.speakers
            delegate: RowLayout {
                id: speakerRow
                required property string modelData
                required property int index
                Layout.fillWidth: true
                spacing: 8
                Rectangle {
                    implicitWidth: 10
                    implicitHeight: 10
                    radius: 5
                    color: Theme.speaker(Theme.speakerInk, speakerRow.index + 1)
                }
                TextField {
                    Layout.fillWidth: true
                    text: speakerRow.modelData
                    placeholderText: "Speaker " + (speakerRow.index + 1)
                    font.pixelSize: 13
                    selectByMouse: true
                    onEditingFinished: panel.transcriber.captions.renameSpeaker(speakerRow.index + 1, text)
                    background: Rectangle {
                        implicitHeight: 30
                        radius: Theme.radius
                        color: Theme.surface
                        border.color: Theme.border
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.border
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: panel.transcriber.captions
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            readonly property int playing: panel.transcriber.captions.revision >= 0
                                           ? panel.transcriber.captions.indexAt(panel.position) : -1
            onPlayingChanged: if (playing >= 0 && !activeFocus) positionViewAtIndex(playing, ListView.Contain)

            Label {
                anchors.centerIn: parent
                visible: list.count === 0
                text: panel.transcriber.busy ? "" : "No captions yet"
                color: Theme.muted
            }

            delegate: Rectangle {
                id: row
                required property int index
                required property real start
                required property string text
                required property int speaker

                width: ListView.view.width - 8
                // Chip space is kept whenever speakers exist so hover can't shift rows.
                readonly property bool chipRow: panel.transcriber.captions.speakers.length > 0
                implicitHeight: Math.max(edit.implicitHeight + (chipRow ? chip.height + 2 : 0), 28) + 8
                radius: Theme.radius
                color: list.playing === index ? Theme.accentBg : (hover.hovered ? Theme.canvas : "transparent")

                HoverHandler { id: hover }

                Label {
                    id: stamp
                    x: 6
                    y: 8
                    text: panel.fmt(row.start)
                    color: list.playing === row.index ? Theme.accent : Theme.muted
                    font.family: Theme.mono
                    font.pixelSize: 11
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: panel.seek(row.start)
                    }
                }
                // Who speaks; click to hand the line to the next speaker.
                Rectangle {
                    id: chip
                    // Unlabeled lines show it on hover so a speaker can be set.
                    visible: row.speaker > 0 || (hover.hovered && panel.transcriber.captions.speakers.length > 0)
                    opacity: row.speaker > 0 ? 1 : 0.6
                    anchors.left: edit.left
                    anchors.leftMargin: 4
                    y: 6
                    width: chipText.implicitWidth + 12
                    height: chipText.implicitHeight + 4
                    radius: height / 2
                    color: row.speaker > 0 ? Theme.speaker(Theme.speakerBg, row.speaker) : Theme.canvas
                    Text {
                        id: chipText
                        anchors.centerIn: parent
                        text: row.speaker > 0
                              ? panel.transcriber.captions.speakers[row.speaker - 1] || ("Speaker " + row.speaker)
                              : "+ speaker"
                        color: row.speaker > 0 ? Theme.speaker(Theme.speakerInk, row.speaker) : Theme.muted
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: panel.transcriber.captions.cycleSpeaker(row.index)
                    }
                }
                TextArea {
                    id: edit
                    anchors.left: stamp.right
                    anchors.leftMargin: 8
                    anchors.right: remove.left
                    y: row.chipRow ? chip.y + chip.height : 0
                    text: row.text
                    wrapMode: TextEdit.Wrap
                    color: Theme.text
                    font.pixelSize: 13
                    padding: 4
                    selectByMouse: true
                    background: Rectangle {
                        radius: 4
                        color: edit.activeFocus ? Theme.surface : "transparent"
                        border.color: edit.activeFocus ? Theme.border : "transparent"
                    }
                    onEditingFinished: panel.transcriber.captions.setText(row.index, text)
                    Keys.onReturnPressed: focus = false
                    Keys.onEscapePressed: { text = row.text; focus = false; }
                }
                Text {
                    id: remove
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    y: 8
                    text: "×"
                    opacity: hover.hovered ? 1 : 0
                    color: Theme.muted
                    font.pixelSize: 14
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: panel.transcriber.captions.remove(row.index)
                    }
                }
            }
        }
    }
}
