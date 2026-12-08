pragma ComponentBehavior: Bound
import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Physicscut

// Model / track / language pickers, speaker toggle and names, transcribe and
// add buttons, then the caption list (click to jump, double-click to edit).
// Transcribing and adding work on the video under the playhead (sourceIndex);
// the list shows every video's captions.
Rectangle {
    id: panel

    required property Transcriber transcriber
    required property url source
    property int sourceIndex: 0
    required property int trackCount
    // In the current video.
    required property real position
    property real duration: 0
    property bool playing: false
    readonly property int pickedTrack: prefs.track
    // A caption's start, in its own video.
    signal seek(int source, real ms)
    // The track picker changed (-1 = all mixed).
    signal trackPicked(int track)

    readonly property var model: modelBox.currentIndex >= 0 ? transcriber.models[modelBox.currentIndex] ?? null : null
    readonly property bool whisper: !prefs.remote && model !== null && model.engine === "Whisper"
    readonly property var apiPresets: [
        { label: "OpenRouter", url: "https://openrouter.ai/api/v1", model: "openai/whisper-large-v3-turbo", env: "OPENROUTER_API_KEY" },
        { label: "OpenAI", url: "https://api.openai.com/v1", model: "whisper-1", env: "OPENAI_API_KEY" },
        { label: "Groq", url: "https://api.groq.com/openai/v1", model: "whisper-large-v3-turbo", env: "GROQ_API_KEY" },
        { label: "Custom", url: "", model: "", env: "OPENAI_API_KEY" }
    ]
    readonly property var apiPreset: apiPresets.find(p => p.label === prefs.apiProvider) ?? apiPresets[apiPresets.length - 1]
    readonly property string apiUrl: (apiPreset.url || prefs.apiUrl).trim()
    property bool customRemoteModel: false
    readonly property int remoteModelIndex: transcriber.remoteModels.findIndex(m => m.id === prefs.apiModel.trim())
    readonly property var remoteModelInfo: remoteModelIndex >= 0 ? transcriber.remoteModels[remoteModelIndex] : null
    readonly property bool remoteCanDiarize: remoteModelInfo !== null
        ? remoteModelInfo.canDiarize
        : prefs.apiModel.toLowerCase().indexOf("diarize") >= 0
    readonly property bool remoteVerboseJson: remoteModelInfo !== null ? remoteModelInfo.verboseJson : true
    readonly property string sessionSummary: {
        const parts = [];
        if (transcriber.sessionTokens > 0) parts.push(transcriber.sessionTokens + " tok");
        if (transcriber.sessionCost > 0) parts.push("$" + transcriber.sessionCost.toFixed(transcriber.sessionCost < 0.01 ? 4 : 3));
        return parts.length > 0 ? "Session: " + parts.join(" · ") : "";
    }
    function refreshRemoteModels() {
        if (prefs.remote && apiUrl !== "") {
            transcriber.fetchRemoteModels(apiUrl, keyField.text);
        }
    }
    Component.onCompleted: refreshRemoteModels()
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
        const track = trackBox.visible ? trackBox.currentIndex - 1 : 0;
        const lang = langBox.visible ? languages[langBox.currentIndex][0] : "auto";
        if (prefs.remote) {
            const url = (apiPreset.url || urlField.text).trim();
            transcriber.startRemote(source, url, keyField.text, modelField.text,
                                    track, trackCount, lang, Math.round(duration),
                                    remoteCanDiarize && speakersBox.checked,
                                    remoteVerboseJson);
            return;
        }
        if (!model) return;
        transcriber.start(source, model.path, track, trackCount, lang,
                          whisper && translate.checked,
                          transcriber.canDiarize && speakersBox.checked);
    }

    color: Theme.panel
    implicitWidth: 340

    Rectangle { width: 1; height: parent.height; color: Theme.divider }

    Settings {
        id: prefs
        location: panel.transcriber.configFile
        category: "captions"
        property string model
        property int track: 0
        property string language: "auto"
        property bool translate: false
        property bool diarize: true
        property bool remote: false
        property string apiProvider: "OpenRouter"
        property string apiUrl: ""
        property string apiModel: "openai/whisper-large-v3-turbo"
        property string apiKey: ""
    }

    component FieldLabel: Text {
        color: Theme.muted
        font.family: Theme.sans
        font.pixelSize: 11
        Layout.alignment: Qt.AlignVCenter
    }

    component ApiField: TextField {
        Layout.fillWidth: true
        implicitHeight: 30
        enabled: !panel.transcriber.busy
        font.family: Theme.mono
        font.pixelSize: 11
        color: Theme.text
        placeholderTextColor: Theme.muted
        selectByMouse: true
        leftPadding: 8
        rightPadding: 8
        Keys.onReturnPressed: focus = false
        Keys.onEscapePressed: focus = false
        background: Rectangle {
            radius: Theme.radius
            color: Theme.field
            border.color: parent.activeFocus ? Theme.accent : "transparent"
        }
    }

    FolderDialog {
        id: folderDialog
        title: "Models folder"
        onAccepted: panel.transcriber.modelsDir = decodeURIComponent(selectedFolder.toString().replace(/^file:\/\/(\/(?=[A-Za-z]:))?/, ""))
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

            // Engine switch: grey segmented control so Transcribe stays the only blue button.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 30
                radius: Theme.radius
                color: Theme.canvas
                enabled: !panel.transcriber.busy
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 2
                    spacing: 2
                    Repeater {
                        model: ["Local model", "Cloud API"]
                        delegate: Btn {
                            required property int index
                            required property string modelData
                            readonly property bool on: prefs.remote === (index === 1)
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            kind: on ? "field" : "ghost"
                            font.pixelSize: 12
                            text: modelData
                            onClicked: {
                                prefs.remote = index === 1;
                                if (prefs.remote) panel.refreshRemoteModels();
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !prefs.remote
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

            GridLayout {
                Layout.fillWidth: true
                visible: prefs.remote
                columns: 2
                columnSpacing: 10
                rowSpacing: 6
                FieldLabel { text: "Provider" }
                Select {
                    Layout.fillWidth: true
                    implicitHeight: 30
                    enabled: !panel.transcriber.busy
                    model: panel.apiPresets.map(p => p.label)
                    currentIndex: panel.apiPresets.indexOf(panel.apiPreset)
                    onActivated: index => {
                        const p = panel.apiPresets[index];
                        prefs.apiProvider = p.label;
                        panel.customRemoteModel = false;
                        if (p.model) modelField.text = p.model;
                        panel.refreshRemoteModels();
                    }
                }
                FieldLabel { text: "URL"; visible: urlField.visible }
                ApiField {
                    id: urlField
                    visible: !panel.apiPreset.url
                    placeholderText: "https://host/v1"
                    Component.onCompleted: text = prefs.apiUrl
                    onTextChanged: prefs.apiUrl = text
                    onEditingFinished: panel.refreshRemoteModels()
                }
                FieldLabel { text: "Model" }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Select {
                        id: remoteModelBox
                        Layout.fillWidth: true
                        implicitHeight: 30
                        visible: panel.transcriber.remoteModels.length > 0 && !panel.customRemoteModel
                        enabled: !panel.transcriber.busy
                        model: panel.transcriber.remoteModels
                                   .map(m => m.id + (m.canDiarize ? " · speakers" : ""))
                                   .concat(["Custom…"])
                        currentIndex: panel.remoteModelIndex >= 0
                            ? panel.remoteModelIndex
                            : panel.transcriber.remoteModels.length
                        onActivated: index => {
                            if (index >= panel.transcriber.remoteModels.length) {
                                panel.customRemoteModel = true;
                                modelField.forceActiveFocus();
                            } else {
                                panel.customRemoteModel = false;
                                modelField.text = panel.transcriber.remoteModels[index].id;
                            }
                        }
                    }
                    ApiField {
                        id: modelField
                        visible: !remoteModelBox.visible
                        placeholderText: panel.apiPreset.model || "whisper-1"
                        Component.onCompleted: text = prefs.apiModel
                        onTextChanged: prefs.apiModel = text
                    }
                    Btn {
                        kind: "field"
                        mono: true
                        implicitHeight: 30
                        implicitWidth: 30
                        font.pixelSize: 12
                        text: panel.transcriber.fetchingModels ? "…" : "↻"
                        enabled: !panel.transcriber.busy && !panel.transcriber.fetchingModels && panel.apiUrl !== ""
                        onClicked: {
                            panel.customRemoteModel = false;
                            panel.refreshRemoteModels();
                        }
                    }
                }
                FieldLabel { text: "API key" }
                ApiField {
                    id: keyField
                    placeholderText: "or $" + panel.apiPreset.env
                    echoMode: TextInput.Password
                    Component.onCompleted: text = prefs.apiKey
                    onTextChanged: prefs.apiKey = text
                    onEditingFinished: panel.refreshRemoteModels()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: panel.trackCount > 1 || panel.whisper || prefs.remote
                Select {
                    id: trackBox
                    Layout.fillWidth: true
                    visible: panel.trackCount > 1
                    enabled: !panel.transcriber.busy
                    model: ["All tracks mixed"].concat(Array.from({ length: panel.trackCount }, (_, i) => "Audio " + (i + 1)))
                    currentIndex: Math.min(prefs.track + 1, panel.trackCount)
                    onActivated: index => {
                        prefs.track = index - 1;
                        panel.trackPicked(prefs.track);
                    }
                }
                Select {
                    id: langBox
                    Layout.fillWidth: true
                    visible: panel.whisper || prefs.remote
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
                visible: prefs.remote ? panel.remoteCanDiarize : panel.transcriber.canDiarize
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
                                onEditingFinished: {
                                    panel.transcriber.captions.renameSpeaker(chip.index + 1, text);
                                    focus = false;
                                }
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
                    enabled: panel.transcriber.busy || (panel.source.toString() !== ""
                        && (prefs.remote ? panel.apiUrl !== "" && prefs.apiModel.trim() !== ""
                                         : panel.model !== null))
                    onClicked: panel.transcriber.busy ? panel.transcriber.cancel() : panel.transcribe()
                }
                Btn {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    text: "Add caption"
                    enabled: !panel.transcriber.busy && panel.source.toString() !== ""
                    onClicked: panel.transcriber.captions.insertAt(panel.position, panel.duration, panel.sourceIndex)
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
                Text {
                    Layout.fillWidth: true
                    visible: prefs.remote && panel.sessionSummary !== ""
                    elide: Text.ElideRight
                    color: Theme.faint
                    font.family: Theme.mono
                    font.pixelSize: 10
                    text: panel.sessionSummary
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
            property bool editingAny: false
            property bool userScrolled: false

            Timer {
                id: resumeSync
                interval: 2500
                onTriggered: list.userScrolled = false
            }
            onMovementStarted: {
                userScrolled = true;
                resumeSync.restart();
            }

            // Active caption at the current playhead.
            readonly property int current: {
                const caps = panel.transcriber.captions;
                if (caps.revision < 0) return -1;
                return caps.indexAt(panel.position, panel.sourceIndex);
            }
            function syncToCurrent() {
                if (current < 0 || editingAny || userScrolled) return;
                positionViewAtIndex(current, panel.playing ? ListView.Center : ListView.Contain);
            }
            onCurrentChanged: syncToCurrent()
            Connections {
                target: panel
                function onPlayingChanged() {
                    if (panel.playing) {
                        list.userScrolled = false;
                        resumeSync.stop();
                        list.syncToCurrent();
                    }
                }
            }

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
                required property real end
                required property string text
                required property int speaker
                required property int source

                readonly property bool on: list.current === index
                readonly property bool named: panel.transcriber.captions.speakers.length > 0
                readonly property bool canSplit: end - start >= 400
                property bool editing: false
                onEditingChanged: list.editingAny = editing

                width: ListView.view.width - 8
                implicitHeight: body.implicitHeight + 18
                radius: 2
                color: on ? Theme.accentRow : hover.hovered ? Theme.rowHover : "transparent"

                Rectangle {
                    visible: row.on
                    width: 2
                    height: parent.height
                    radius: 1
                    color: Theme.accent
                }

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
                    onClicked: panel.seek(row.source, row.start)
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
                    width: row.width - x - 44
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
                        Keys.onReturnPressed: event => {
                            if (event.modifiers & (Qt.ShiftModifier | Qt.ControlModifier)) {
                                const raw = text;
                                const lead = raw.length - raw.replace(/^\s+/, "").length;
                                const pos = Math.max(0, cursorPosition - lead);
                                row.editing = false;
                                if (raw.trim() !== row.text) {
                                    panel.transcriber.captions.setText(row.index, raw);
                                }
                                panel.transcriber.captions.split(row.index, -1, pos);
                            } else {
                                finish();
                            }
                        }
                        Keys.onEscapePressed: {
                            text = row.text;
                            row.editing = false;
                        }
                    }
                }
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    y: 8
                    spacing: 6
                    opacity: hover.hovered ? 1 : 0
                    Item {
                        id: splitBtn
                        visible: row.canSplit
                        width: 14
                        height: 16
                        HoverHandler { id: splitHover }
                        ToolTip.visible: splitHover.hovered
                        ToolTip.delay: 300
                        ToolTip.text: "Split caption (Shift+Enter at cursor while editing)"
                        Row {
                            anchors.centerIn: parent
                            spacing: 2
                            Rectangle {
                                width: 4
                                height: 9
                                radius: 1
                                color: splitHover.hovered ? Theme.textBright : Theme.muted
                            }
                            Rectangle {
                                width: 4
                                height: 9
                                radius: 1
                                color: splitHover.hovered ? Theme.textBright : Theme.muted
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -3
                            cursorShape: Qt.PointingHandCursor
                            onClicked: panel.transcriber.captions.split(row.index, row.source === panel.sourceIndex ? panel.position : -1)
                        }
                    }
                    Text {
                        id: removeBtn
                        text: "×"
                        color: removeHover.hovered ? Theme.textBright : Theme.muted
                        font.pixelSize: 14
                        HoverHandler { id: removeHover }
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
}
