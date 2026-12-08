pragma ComponentBehavior: Bound
import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Physicscut

Popup {
    id: dlg

    required property url source
    required property Timeline timeline
    required property int audioTracks
    property var audioTrackLabels: []
    property int sourceHeight: 0
    required property CaptionList captions
    property url configFile

    signal aboutToOverwrite()
    signal overwritten(url file)

    readonly property alias keyframes: exporter.keyframes
    function stepKeyframe(url, ms, direction) { return exporter.stepKeyframe(url, ms, direction); }
    function probe(url) { exporter.probe(url); }

    property bool lossless: true
    property bool separate: false
    property bool overwrite: false
    property string format: "mp4"
    property int scaleHeight: 0
    property int quality: 0
    property int audioTrack: -1
    property int rotation: 0
    property url output
    property url saved
    property int savedClips: 0

    readonly property var heights: [1080, 720].filter(h => sourceHeight === 0 || h < sourceHeight)
    // Clips that touch in the same video export as one.
    readonly property int clipCount: {
        const cs = timeline.clips;
        let n = 0;
        for (let i = 0; i < cs.length; i++) {
            if (i === 0 || cs[i].source !== cs[i - 1].source || cs[i].in !== cs[i - 1].out) n++;
        }
        return n;
    }
    readonly property bool severalVideos: timeline.clips.some(c => c.source !== timeline.clips[0].source)
    readonly property bool canJoin: exporter.keyframesReady && timeline.clips.length > 0
                                    && exporter.canJoinLossless(timeline)
    onCanJoinChanged: if (!canJoin) lossless = false
    readonly property bool canOverwrite: !(clipCount > 1 && separate) && !severalVideos

    modal: true
    anchors.centerIn: Overlay.overlay
    width: 540
    padding: 20
    closePolicy: exporter.busy ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside

    background: Rectangle {
        color: Theme.panel
        radius: 8
        border.color: Theme.divider
    }

    function suggest() {
        const s = source.toString();
        const dot = s.lastIndexOf(".");
        const stem = dot > s.lastIndexOf("/") ? s.slice(0, dot) : s;
        return stem + "-cut." + format;
    }
    function localPath(u) { return decodeURIComponent(u.toString().replace(/^file:\/\/(\/(?=[A-Za-z]:))?/, "")); }

    onOpened: {
        saved = "";
        savedClips = 0;
        rotation = 0;
        overwrite = false;
        if (audioTrack >= audioTracks) audioTrack = -1;
        if (!canJoin) lossless = false;
        if (clipCount <= 1) separate = false;
        if (scaleHeight > 0 && heights.indexOf(scaleHeight) < 0) scaleHeight = 0;
        if (scaleHeight > 0 || (captions.count > 0 && burnBox.checked)) lossless = false;
        output = suggest();
    }
    onFormatChanged: if (!exporter.busy) output = suggest()
    onLosslessChanged: if (!exporter.busy) output = suggest()

    Settings {
        id: prefs
        location: dlg.configFile
        category: "export"
        property alias soft: softBox.checked
        property alias burn: burnBox.checked
        property alias srt: srtBox.checked
        property alias vtt: vttBox.checked
        property alias names: namesBox.checked
        property string encoder: ""
        property alias quality: dlg.quality
        property alias format: dlg.format
    }

    Exporter {
        id: exporter
        onAboutToOverwrite: dlg.aboutToOverwrite()
        onFinished: (ok, out) => {
            if (ok) {
                dlg.saved = out;
                if (dlg.overwrite) dlg.overwritten(out);
            }
        }
    }
    // Probe ahead of time so the snap note is ready when the dialog opens.
    Connections {
        target: dlg
        function onSourceChanged() { if (dlg.source.toString() !== "") exporter.probe(dlg.source); }
    }
    Component.onCompleted: if (source.toString() !== "") exporter.probe(source)

    FileDialog {
        id: saveDialog
        fileMode: FileDialog.SaveFile
        selectedFile: dlg.output
        nameFilters: ["Video (*.mp4 *.mkv *.mov)", "All files (*)"]
        onAccepted: dlg.output = selectedFile
    }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            text: "Export"
            color: Theme.text
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 14
            rowSpacing: 8
            enabled: !exporter.busy

            Label { text: "Lossless cut"; color: Theme.textDim; Layout.alignment: Qt.AlignVCenter }
            Row {
                spacing: 6
                Btn {
                    text: "On"
                    primary: dlg.lossless
                    enabled: dlg.canJoin
                    onClicked: {
                        dlg.lossless = true;
                        dlg.scaleHeight = 0;
                        burnBox.checked = false;
                    }
                }
                Btn {
                    text: "Off"
                    primary: !dlg.lossless
                    onClicked: dlg.lossless = false
                }
            }

            Label { visible: dlg.clipCount > 1; text: "Clips"; color: Theme.textDim; Layout.alignment: Qt.AlignVCenter }
            Row {
                visible: dlg.clipCount > 1
                spacing: 6
                Btn { text: "Merge"; primary: !dlg.separate; onClicked: dlg.separate = false }
                Btn {
                    text: "Separate (" + dlg.clipCount + ")"
                    primary: dlg.separate
                    onClicked: {
                        dlg.separate = true;
                        dlg.overwrite = false;
                    }
                }
            }

            Label { text: "Format"; color: dlg.overwrite ? Theme.faint : Theme.textDim; Layout.alignment: Qt.AlignVCenter }
            Row {
                spacing: 6
                enabled: !dlg.overwrite
                Btn { text: "MP4"; primary: dlg.format === "mp4"; onClicked: dlg.format = "mp4" }
                Btn { text: "MKV"; primary: dlg.format === "mkv"; onClicked: dlg.format = "mkv" }
            }

            Label { text: "Resolution"; color: Theme.textDim; Layout.alignment: Qt.AlignVCenter }
            Row {
                spacing: 6
                Btn { text: "Original"; primary: dlg.scaleHeight === 0; onClicked: dlg.scaleHeight = 0 }
                Repeater {
                    model: dlg.heights
                    delegate: Btn {
                        required property int modelData
                        text: modelData + "p"
                        primary: dlg.scaleHeight === modelData
                        onClicked: {
                            dlg.scaleHeight = modelData;
                            dlg.lossless = false;
                        }
                    }
                }
            }

            Label {
                visible: dlg.audioTracks > 0
                text: "Audio"
                color: Theme.textDim
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 6
            }
            Flow {
                visible: dlg.audioTracks > 0
                Layout.fillWidth: true
                spacing: 6
                Btn {
                    text: dlg.audioTracks > 1 ? "All" : "Keep"
                    primary: dlg.audioTrack === -1
                    onClicked: dlg.audioTrack = -1
                }
                Repeater {
                    model: dlg.audioTracks > 1 ? dlg.audioTracks : 0
                    delegate: Btn {
                        required property int index
                        text: dlg.audioTrackLabels[index] || ("Track " + (index + 1))
                        primary: dlg.audioTrack === index
                        onClicked: dlg.audioTrack = index
                    }
                }
                Btn { text: "Remove"; primary: dlg.audioTrack === -2; onClicked: dlg.audioTrack = -2 }
            }

            Label { text: "Rotate"; color: Theme.textDim; Layout.alignment: Qt.AlignVCenter }
            Row {
                spacing: 6
                Repeater {
                    model: [0, 90, 180, 270]
                    delegate: Btn {
                        required property int modelData
                        mono: true
                        text: modelData + "°"
                        primary: dlg.rotation === modelData
                        onClicked: dlg.rotation = modelData
                    }
                }
            }

            Label { text: "Quality"; color: dlg.lossless ? Theme.faint : Theme.textDim; Layout.alignment: Qt.AlignVCenter }
            Row {
                spacing: 6
                enabled: !dlg.lossless
                opacity: enabled ? 1 : 0.45
                Repeater {
                    model: [{ label: "High", step: 0 }, { label: "Medium", step: 1 }, { label: "Low", step: 2 }]
                    delegate: Btn {
                        required property var modelData
                        text: modelData.label
                        primary: !dlg.lossless && dlg.quality === modelData.step
                        onClicked: dlg.quality = modelData.step
                    }
                }
            }

            Label { text: "Encoder"; color: dlg.lossless ? Theme.faint : Theme.textDim; Layout.alignment: Qt.AlignVCenter }
            Select {
                id: encoderBox
                enabled: !dlg.lossless
                opacity: enabled ? 1 : 0.45
                Layout.fillWidth: true
                model: exporter.encoders
                textRole: "label"
                valueRole: "name"
                function sync() {
                    const i = exporter.encoders.findIndex(e => e.name === prefs.encoder);
                    currentIndex = i >= 0 ? i : 0;
                }
                onActivated: prefs.encoder = String(currentValue ?? "")
                Component.onCompleted: sync()
                Connections {
                    target: exporter
                    function onEncodersChanged() { encoderBox.sync(); }
                }
            }
        }

        ColumnLayout {
            visible: dlg.captions.count > 0
            enabled: !exporter.busy
            spacing: 8
            Layout.fillWidth: true

            Label {
                text: "Captions"
                color: Theme.text
                font.weight: Font.DemiBold
            }
            Check { id: softBox; text: "Subtitle track viewers can turn on or off"; checked: true }
            Check {
                id: burnBox
                text: "Burn into the picture (uses Re-encode)"
                onToggled: if (checked) dlg.lossless = false
            }
            Check {
                id: namesBox
                visible: dlg.captions.speakers.length > 0
                text: "Speaker names in captions"
                checked: true
            }
            RowLayout {
                spacing: 16
                Check { id: srtBox; text: "Save .srt" }
                Check { id: vttBox; text: "Save .vtt" }
            }
        }

        RowLayout {
            visible: !dlg.overwrite
            spacing: 8
            Layout.fillWidth: true
            TextField {
                Layout.fillWidth: true
                text: dlg.localPath(dlg.output)
                enabled: !exporter.busy
                font.family: Theme.mono
                font.pixelSize: 12
                color: Theme.text
                selectByMouse: true
                onEditingFinished: {
                    const p = text.replace(/\\/g, "/");
                    dlg.output = (p.startsWith("/") ? "file://" : "file:///") + p;
                }
                background: Rectangle { radius: Theme.radius; color: Theme.field; implicitHeight: 32 }
            }
            Btn { text: "Browse"; enabled: !exporter.busy; onClicked: saveDialog.open() }
        }

        Label {
            visible: dlg.overwrite
            Layout.fillWidth: true
            text: "WARNING: Original file will be overwritten, this cannot be undone."
            wrapMode: Text.Wrap
            color: Theme.errorText
            font.pixelSize: 11
        }

        ProgressBar {
            id: bar
            visible: exporter.busy
            Layout.fillWidth: true
            value: exporter.progress
            background: Rectangle { implicitHeight: 2; radius: 1; color: Theme.field }
            contentItem: Item {
                Rectangle {
                    width: bar.visualPosition * parent.width
                    height: parent.height
                    radius: 2
                    color: Theme.accent
                }
            }
        }

        Label {
            visible: exporter.error !== ""
            Layout.fillWidth: true
            text: exporter.error
            wrapMode: Text.Wrap
            color: Theme.errorText
            font.family: Theme.mono
            font.pixelSize: 11
            padding: 8
            background: Rectangle { color: Theme.errorBg; radius: Theme.radius }
        }

        Label {
            visible: dlg.saved.toString() !== ""
            Layout.fillWidth: true
            text: dlg.savedClips > 1
                ? "Saved " + dlg.savedClips + " clips (first: " + dlg.localPath(dlg.saved) + ")"
                : "Saved " + dlg.localPath(dlg.saved)
            wrapMode: Text.Wrap
            color: Theme.okText
            padding: 8
            background: Rectangle { color: Theme.okBg; radius: Theme.radius }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Check {
                id: overwriteBox
                text: "Overwrite original"
                enabled: !exporter.busy && dlg.canOverwrite
                checked: dlg.overwrite
                onToggled: dlg.overwrite = checked
            }
            Item { Layout.fillWidth: true }
            Btn {
                visible: dlg.saved.toString() !== ""
                text: "Show folder"
                onClicked: {
                    const s = dlg.saved.toString();
                    Qt.openUrlExternally(s.slice(0, s.lastIndexOf("/")));
                }
            }
            Btn {
                text: exporter.busy ? "Cancel" : "Close"
                onClicked: exporter.busy ? exporter.cancel() : dlg.close()
            }
            Btn {
                text: "Export"
                primary: true
                enabled: !exporter.busy
                onClicked: {
                    dlg.saved = "";
                    const splitOut = dlg.clipCount > 1 && dlg.separate;
                    const hasCaptions = dlg.captions.count > 0;
                    dlg.savedClips = splitOut ? dlg.clipCount : 1;
                    exporter.start(dlg.source, dlg.output, dlg.timeline, dlg.captions, {
                        lossless: dlg.lossless,
                        encoder: encoderBox.currentValue ?? "libx264",
                        audioTracks: dlg.audioTracks,
                        audioTrack: dlg.audioTrack,
                        rotation: dlg.rotation,
                        scaleHeight: dlg.lossless ? 0 : dlg.scaleHeight,
                        quality: dlg.quality,
                        separate: splitOut,
                        overwrite: dlg.canOverwrite && dlg.overwrite,
                        soft: hasCaptions && softBox.checked,
                        burn: hasCaptions && burnBox.checked,
                        srt: hasCaptions && srtBox.checked,
                        vtt: hasCaptions && vttBox.checked,
                        names: hasCaptions && namesBox.visible && namesBox.checked
                    });
                }
            }
        }
    }
}
