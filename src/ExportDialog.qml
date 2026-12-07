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
    required property CaptionList captions

    property bool lossless: true
    property url output
    property url saved

    modal: true
    anchors.centerIn: Overlay.overlay
    width: 520
    padding: 24
    closePolicy: exporter.busy ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside

    background: Rectangle {
        color: Theme.panel
        radius: 8
        border.color: Theme.divider
    }

    function suggest() {
        const s = source.toString();
        const dot = s.lastIndexOf(".");
        const ext = lossless && dot > s.lastIndexOf("/") ? s.slice(dot) : ".mp4";
        return (dot > s.lastIndexOf("/") ? s.slice(0, dot) : s) + "-cut" + ext;
    }
    function localPath(u) { return decodeURIComponent(u.toString().replace(/^file:\/{3}/, "")); }

    onOpened: {
        saved = "";
        output = suggest();
    }
    onLosslessChanged: if (!exporter.busy) output = suggest()

    Settings {
        id: prefs
        category: "export"
        property alias soft: softBox.checked
        property alias burn: burnBox.checked
        property alias srt: srtBox.checked
        property alias vtt: vttBox.checked
        property alias names: namesBox.checked
        property alias encoder: encoderBox.currentIndex
    }

    Exporter {
        id: exporter
        onFinished: (ok, out) => { if (ok) dlg.saved = out; }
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
        spacing: 16

        Label {
            text: "Export"
            color: Theme.text
            font.pixelSize: 20
            font.weight: Font.DemiBold
        }

        RowLayout {
            spacing: 0
            Repeater {
                model: [{ label: "Lossless", value: true }, { label: "Re-encode", value: false }]
                delegate: Btn {
                    required property var modelData
                    required property int index
                    text: modelData.label
                    primary: dlg.lossless === modelData.value
                    enabled: !exporter.busy
                    onClicked: {
                        dlg.lossless = modelData.value;
                        if (dlg.lossless) burnBox.checked = false;
                    }
                    Layout.preferredWidth: 120
                }
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.muted
            text: {
                if (dlg.timeline.clips.length === 0)
                    return "Nothing to export: every part is cut.";
                if (!dlg.lossless)
                    return "Frame exact. Slower, and quality depends on the encoder.";
                if (!exporter.keyframesReady)
                    return "Fast, no quality loss. Reading keyframes...";
                const snap = exporter.maxSnap(dlg.timeline);
                return snap > 0
                    ? "Fast, no quality loss. Clip starts move back to the previous keyframe, up to " + (snap / 1000).toFixed(2) + " s earlier."
                    : "Fast, no quality loss. Every clip already starts on a keyframe.";
            }
        }

        Select {
            id: encoderBox
            visible: !dlg.lossless
            enabled: !exporter.busy
            Layout.fillWidth: true
            model: exporter.encoders
            textRole: "label"
            valueRole: "name"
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
                onEditingFinished: dlg.output = "file:///" + text.replace(/\\/g, "/")
                background: Rectangle { radius: Theme.radius; color: Theme.field; implicitHeight: 32 }
            }
            Btn { text: "Browse"; enabled: !exporter.busy; onClicked: saveDialog.open() }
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
            text: "Saved " + dlg.localPath(dlg.saved)
            wrapMode: Text.Wrap
            color: Theme.okText
            padding: 8
            background: Rectangle { color: Theme.okBg; radius: Theme.radius }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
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
                    exporter.start(dlg.source, dlg.output, dlg.timeline, dlg.captions, {
                        lossless: dlg.lossless,
                        encoder: encoderBox.currentValue ?? "libx264",
                        audioTracks: dlg.audioTracks,
                        soft: softBox.checked,
                        burn: burnBox.checked,
                        srt: srtBox.checked,
                        vtt: vttBox.checked,
                        names: namesBox.visible && namesBox.checked
                    });
                }
            }
        }
    }
}
