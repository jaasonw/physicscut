pragma ComponentBehavior: Bound
import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Physicscut

// Model / track / language pickers, speaker toggle and names, transcribe and
// add buttons, then the caption list (click to jump, double-click to edit).
Rectangle {
    id: panel

    required property Transcriber transcriber
    required property url source
    required property int trackCount
    required property real position
    property real duration: 0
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

    color: Theme.panel
    implicitWidth: 340

    Rectangle { width: 1; height: parent.height; color: Theme.divider }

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
        anchors.leftMargin: 1
        spacing: 0

        // Controls.
        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            Layout.bottomMargin: 14
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: "Captions"
                    color: Theme.text
                    font.family: Theme.sans
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                Text {
                    text: panel.transcriber.captions.count + " lines"
                    color: Theme.muted
                    font.family: Theme.mono
                    font.pixelSize: 11
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Select {
                    id: modelBox
                    Layout.fillWidth: true
                    visible: panel.transcriber.models.length > 0
                    enabled: !panel.transcriber.busy
                    model: panel.transcriber.models.map(m => m.name + " · " + m.engine.toLowerCase())
                    onActivated: index => prefs.model = panel.transcriber.models[index].path
                    Component.onCompleted: {
                        const i = panel.transcriber.models.findIndex(m => m.path === prefs.model);
                        currentIndex = i >= 0 ? i : 0;
                    }
                }
                Text {
                    visible: panel.transcriber.models.length === 0
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.muted
                    font.family: Theme.sans
                    font.pixelSize: 12
                    text: "No speech models in " + panel.transcriber.modelsDir
                }
                Btn {
                    kind: "field"
                    text: "Models…"
                    implicitHeight: 32
                    font.pixelSize: 12
                    enabled: !panel.transcriber.busy
                    onClicked: folderDialog.open()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: trackBox.visible || langBox.visible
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
            }

            Check {
                id: translate
                visible: panel.whisper
                enabled: !panel.transcriber.busy
                text: "Translate to English"
                checked: prefs.translate
                onToggled: prefs.translate = checked
            }

            Toggle {
                id: speakersBox
                Layout.fillWidth: true
                visible: panel.transcriber.canDiarize
                enabled: !panel.transcriber.busy
                text: "Tell speakers apart"
                checked: prefs.diarize
                onToggled: prefs.diarize = checked
            }

            // Speaker names, editable in place.
            Flow {
                Layout.fillWidth: true
                Layout.topMargin: -4
                spacing: 6
                visible: panel.transcriber.captions.speakers.length > 0
                Repeater {
                    model: panel.transcriber.captions.speakers
                    delegate: Rectangle {
                        id: chip
                        required property string modelData
                        required property int index
                        width: chipRow.implicitWidth + 19
                        height: 26
                        radius: Theme.radius
                        color: chipHover.hovered ? Theme.fieldHover : Theme.field
                        HoverHandler { id: chipHover }
                        Row {
                            id: chipRow
                            x: 9
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 7
                                height: 7
                                radius: 2
                                color: Theme.speaker(Theme.speakerInk, chip.index + 1)
                            }
                            TextInput {
                                width: Math.min(Math.max(20, contentWidth), 110)
                                text: chip.modelData
                                color: Theme.text
                                font.family: Theme.sans
                                font.pixelSize: 12
                                selectByMouse: true
                                clip: true
                                onEditingFinished: panel.transcriber.captions.renameSpeaker(chip.index + 1, text)
                                Text {
                                    visible: parent.text === ""
                                    text: "Speaker " + (chip.index + 1)
                                    color: Theme.muted
                                    font: parent.font
                                }
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Btn {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    primary: !panel.transcriber.busy
                    text: panel.transcriber.busy ? "Cancel" : "Transcribe"
                    enabled: panel.transcriber.busy || (panel.model !== null && panel.source.toString() !== "")
                    onClicked: panel.transcriber.busy ? panel.transcriber.cancel() : panel.transcribe()
                }
                Btn {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    text: "Add caption"
                    enabled: !panel.transcriber.busy && panel.source.toString() !== ""
                    onClicked: panel.transcriber.captions.insertAt(panel.position, panel.duration)
                }
            }

            // Progress and status, only while there's something to say.
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: panel.transcriber.busy || panel.transcriber.status !== "" || panel.transcriber.error !== ""
                Text {
                    Layout.fillWidth: true
                    visible: panel.transcriber.status !== ""
                    elide: Text.ElideRight
                    color: Theme.muted
                    font.family: Theme.mono
                    font.pixelSize: 11
                    text: panel.transcriber.status + (panel.transcriber.busy && panel.transcriber.progress > 0
                          ? "  " + Math.round(panel.transcriber.progress * 100) + "%" : "")
                }
                Rectangle {
                    Layout.fillWidth: true
                    visible: panel.transcriber.busy
                    implicitHeight: 2
                    color: Theme.field
                    Rectangle {
                        width: parent.width * panel.transcriber.progress
                        height: parent.height
                        color: Theme.accent
                    }
                }
                Text {
                    Layout.fillWidth: true
                    visible: panel.transcriber.error !== ""
                    text: panel.transcriber.error
                    wrapMode: Text.Wrap
                    color: Theme.errorText
                    font.family: Theme.sans
                    font.pixelSize: 12
                    padding: 8
                    Rectangle { z: -1; anchors.fill: parent; radius: Theme.radius; color: Theme.errorBg }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.divider
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 8
            clip: true
            model: panel.transcriber.captions
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                contentItem: Rectangle { implicitWidth: 6; radius: 2; color: "#4A4A4A" }
            }

            // New captions open for typing, wherever they were added from.
            Connections {
                target: panel.transcriber.captions
                function onInserted(row) {
                    list.focusRow = row;
                    list.positionViewAtIndex(row, ListView.Contain);
                }
            }

            // Row whose text box should take focus once its delegate exists.
            property int focusRow: -1

            // The playing caption, or the last one before the playhead.
            readonly property int current: {
                const caps = panel.transcriber.captions;
                if (caps.revision < 0) return -1;
                const i = caps.indexAt(panel.position);
                return i;
            }
            onCurrentChanged: if (current >= 0 && !activeFocus) positionViewAtIndex(current, ListView.Contain)

            Text {
                anchors.centerIn: parent
                visible: list.count === 0
                text: panel.transcriber.busy ? "" : "No captions yet"
                color: Theme.faint
                font.family: Theme.sans
                font.pixelSize: 12
            }

            delegate: Rectangle {
                id: row
                required property int index
                required property real start
                required property string text
                required property int speaker

                readonly property bool on: list.current === index
                readonly property bool named: panel.transcriber.captions.speakers.length > 0
                property bool editing: false

                width: ListView.view.width - 8
                implicitHeight: body.implicitHeight + 18
                radius: 2
                color: on ? Theme.accentRow : hover.hovered ? Theme.rowHover : "transparent"

                readonly property bool wantsFocus: list.focusRow === index
                function startEditing() {
                    editing = true;
                    edit.forceActiveFocus();
                    edit.cursorPosition = edit.length;
                }
                function takeFocus() {
                    startEditing();
                    list.focusRow = -1;
                }
                onWantsFocusChanged: if (wantsFocus) takeFocus()
                Component.onCompleted: if (wantsFocus) takeFocus()

                HoverHandler { id: hover }
                MouseArea {
                    anchors.fill: parent
                    onClicked: panel.seek(row.start)
                    onDoubleClicked: row.startEditing()
                }

                Text {
                    x: 10
                    y: 10
                    width: 48
                    text: panel.fmt(row.start)
                    color: row.on ? Theme.text : Theme.faint
                    font.family: Theme.mono
                    font.pixelSize: 11
                }
                Column {
                    id: body
                    x: 68
                    y: 9
                    width: row.width - x - 24
                    spacing: 2
                    // Who speaks; click to hand the line to the next speaker.
                    Text {
                        visible: row.named
                        text: row.speaker > 0
                              ? panel.transcriber.captions.speakers[row.speaker - 1] || ("Speaker " + row.speaker)
                              : "+ speaker"
                        color: row.speaker > 0 ? Theme.speaker(Theme.speakerInk, row.speaker) : Theme.faint
                        font.family: Theme.sans
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -3
                            cursorShape: Qt.PointingHandCursor
                            onClicked: panel.transcriber.captions.cycleSpeaker(row.index)
                        }
                    }
                    TextEdit {
                        id: edit
                        width: parent.width
                        text: row.text
                        readOnly: !row.editing
                        wrapMode: TextEdit.Wrap
                        color: row.on || row.editing ? Theme.textBright : Theme.textBody
                        font.family: Theme.sans
                        font.pixelSize: 13
                        selectByMouse: row.editing
                        selectionColor: Theme.accent
                        // Clicks fall through to the row until editing starts.
                        enabled: row.editing
                        Rectangle {
                            z: -1
                            visible: row.editing
                            anchors.fill: parent
                            anchors.margins: -4
                            radius: 2
                            color: Theme.void_
                            border.color: Theme.accent
                        }
                        function finish() {
                            panel.transcriber.captions.setText(row.index, text);
                            row.editing = false;
                        }
                        onActiveFocusChanged: if (!activeFocus && row.editing) finish()
                        Keys.onReturnPressed: finish()
                        Keys.onEscapePressed: {
                            text = row.text;
                            row.editing = false;
                        }
                    }
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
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
