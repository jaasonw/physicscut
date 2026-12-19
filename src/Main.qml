pragma ComponentBehavior: Bound
import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMultimedia

ApplicationWindow {
    id: win

    // Command-line videos: the first opens, the rest are added after it.
    required property list<url> initialFiles
    readonly property bool loaded: timeline.duration > 0
    // Track ms under the playhead (see Edit); the player shows the video there.
    property real playhead: 0
    // {source, ms, origin} at the playhead. Reads clips so edits re-run it.
    readonly property var here: timeline.clips.length >= 0 ? timeline.locate(playhead) : null
    readonly property int curSource: here ? here.source : 0
    readonly property real srcMs: here ? here.ms : 0
    readonly property var curInfo: timeline.sources[curSource] ?? { url: "", duration: 0, audioTracks: 0 }
    // Playback wanted, across the reloads of switching videos.
    property bool rolling: false
    // Transport track choice, kept across videos.
    property int pickedTrack: 0
    // Track the waveform shows: whichever picker moved last (-1 = mixed).
    property int waveTrack: 0
    // Videos waiting to be probed and added.
    property var addQueue: []
    readonly property bool isMac: Qt.platform.os === "osx"
    property bool helpVisible: false
    property real playbackSpeed: 1.0
    readonly property var playbackSpeeds: [0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0]
    readonly property bool typing: activeFocusItem !== null
        && (activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit)
    readonly property bool overlayOpen: helpVisible || exportDialog.opened || confirm.opened
    // Something openAll or quitting would throw away.
    readonly property bool dirty: loaded && (history.canUndo || history.canRedo
        || transcriber.captions.count > 0 || timeline.sources.length > 1)
    property bool quitConfirmed: false
    readonly property bool editing: loaded && !overlayOpen && !typing

    width: 1320
    height: 860
    minimumWidth: 1000
    minimumHeight: 640
    visible: true
    // Frameless: TitleBar draws the window controls, as in the design.
    flags: Qt.Window | Qt.FramelessWindowHint
    title: loaded ? fileName(timeline.sources[0].url) + (timeline.sources.length > 1 ? " +" + (timeline.sources.length - 1) : "")
                    + " - physicscut" : "physicscut"
    color: Theme.canvas
    font.family: Theme.sans
    font.pixelSize: 13
    // Dark defaults for anything not styled by hand (dialogs, popups).
    palette.window: Theme.canvas
    palette.windowText: Theme.text
    palette.text: Theme.text
    palette.base: Theme.field
    palette.button: Theme.field
    palette.buttonText: Theme.text
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.textBright
    palette.placeholderText: Theme.muted
    palette.mid: Theme.field
    palette.dark: Theme.divider

    function fileName(u) {
        const s = decodeURIComponent(u.toString());
        return s.slice(s.lastIndexOf("/") + 1);
    }
    function fmt(ms) {
        const t = Math.max(0, Math.round(ms / 10));
        const cs = t % 100, s = Math.floor(t / 100) % 60, m = Math.floor(t / 6000);
        return m + ":" + String(s).padStart(2, "0") + "." + String(cs).padStart(2, "0");
    }
    // Replaces the edit with the first video; the rest are added after it.
    function openAll(list) {
        const urls = Array.from(list);
        if (urls.length === 0) return;
        errorBar.text = "";
        rolling = false;
        timeline.open("", 0, 0);
        transcriber.captions.clear();
        history.clear();
        playhead = 0;
        addQueue = urls.slice(1);
        player.pendingMs = -1;
        player.origin = 0;
        player.opening = true;
        player.loadStarted = false;
        player.source = urls[0];
        player.pause();
    }
    function open(u) { openAll([u]); }
    function askFirst(heading, message, action, go) {
        if (!dirty) {
            go();
            return;
        }
        confirm.heading = heading;
        confirm.message = message;
        confirm.action = action;
        confirm.go = go;
        confirm.open();
    }
    function requestOpen(list) {
        const urls = Array.from(list);
        if (urls.length === 0) return;
        askFirst("Replace the current edit?",
                 "Opening a new video clears the timeline, captions and undo history. "
                 + "To keep them, drop the video on the timeline to add it instead.",
                 "Open", () => openAll(urls));
    }
    function addVideos(list) {
        const urls = Array.from(list);
        if (!loaded && !player.opening) {
            openAll(urls);
            return;
        }
        addQueue = addQueue.concat(urls);
        if (!player.opening && probe.source.toString() === "") nextAdd();
    }
    function nextAdd() {
        if (addQueue.length === 0) return;
        probe.source = addQueue[0];
        addQueue = addQueue.slice(1);
    }
    // A probed video goes in after the clip under the playhead.
    function added(u, duration, tracks) {
        probe.source = "";
        const i = timeline.addSource(u, duration, tracks, playhead);
        if (i >= 0) {
            exportDialog.probe(u);
            show(timeline.trackOf(i, 0), false);
        }
        nextAdd();
    }
    // Shows track time t, loading its video first when another is up.
    function show(t, andPlay) {
        const at = timeline.locate(t);
        if (!at) return;
        playhead = t;
        const url = timeline.sources[at.source].url;
        player.origin = at.origin;
        if (player.source.toString() !== url.toString() || player.pendingMs >= 0) {
            player.pendingMs = at.ms;
            player.pendingPlay = andPlay;
            if (player.source.toString() !== url.toString()) {
                player.loadStarted = false;
                player.source = url;
            }
            return;
        }
        player.position = at.ms;
        if (andPlay && !player.playing) player.play();
    }
    function seekTo(t) { show(Math.min(Math.max(0, t), timeline.duration), rolling); }
    // After an edit the playhead's footage may sit in another video now.
    function resync() {
        // The last clip went: nothing is left to play.
        if (!loaded && !player.opening) {
            rolling = false;
            player.pause();
            return;
        }
        if (player.opening) return;
        const t = Math.min(playhead, timeline.duration);
        const at = timeline.locate(t);
        if (!at) return;
        if (timeline.sources[at.source].url.toString() === player.source.toString() && at.origin === player.origin) {
            playhead = t;
            return;
        }
        show(t, rolling);
    }
    function togglePlay() {
        if (rolling) {
            rolling = false;
            player.pause();
            return;
        }
        let p = timeline.nextPlayable(playhead);
        if (p >= timeline.duration) p = timeline.nextPlayable(0);
        rolling = true;
        show(p, true);
    }
    // The loaded video ran out: carry on with the next clip, if any.
    function advance() {
        if (!rolling || player.playing || player.pendingMs >= 0) return;
        const next = timeline.nextPlayable(player.origin + player.duration);
        if (next >= timeline.duration) rolling = false;
        else show(next, true);
    }
    function removeOrRestore() {
        const i = timeline.clipAt(playhead);
        if (i >= 0) timeline.remove(i);
        else timeline.fillGap(playhead);
    }
    function trimToPlayhead(start) {
        timeline.trim(timeline.clipAt(playhead), start, playhead, true);
    }
    // Moves the clip under the playhead one place, keeping the playhead on its frame.
    function moveClipBy(direction) {
        const i = timeline.clipAt(playhead);
        if (i < 0) return;
        const into = playhead - timeline.clips[i].start;
        if (timeline.move(i, i + direction)) seekTo(timeline.clips[i + direction].start + into);
    }
    function seekBy(ms) { seekTo(playhead + ms); }
    function stepPlaybackSpeed(delta) {
        let i = playbackSpeeds.indexOf(playbackSpeed);
        if (i < 0) i = playbackSpeeds.indexOf(1.0);
        playbackSpeed = playbackSpeeds[Math.max(0, Math.min(playbackSpeeds.length - 1, i + delta))];
    }

    Component.onCompleted: openAll(initialFiles)
    onClosing: close => {
        if (quitConfirmed || !dirty) return;
        close.accepted = false;
        askFirst("Quit physicscut?",
                 "The timeline, captions and undo history are not saved. Export first to keep your edit.",
                 "Quit", () => {
                     quitConfirmed = true;
                     win.close();
                 });
    }

    MediaPlayer {
        id: player
        videoOutput: video
        playbackRate: win.playbackSpeed
        // Slider position is perceptual; the output wants linear gain. A cubic
        // curve is the usual fit (QtAudio.convertVolume isn't exposed to QML).
        audioOutput: AudioOutput {
            volume: Math.pow(prefs.volume, 3)
            muted: prefs.muted
        }
        onErrorOccurred: (error, message) => errorBar.text = message

        // Track ms where the loaded video starts in the run being shown.
        property real origin: 0
        // Source ms to show once a newly set video loads (-1: none waiting).
        property real pendingMs: -1
        property bool pendingPlay: false
        // The first video is loading; the edit starts once its length is known.
        property bool opening: false
        // Switching videos first reports the old one as loaded again; only a
        // load that follows the new one starting counts.
        property bool loadStarted: false

        onMediaStatusChanged: {
            if (mediaStatus === MediaPlayer.InvalidMedia) {
                pendingMs = -1;
                opening = false;
                win.rolling = false;
                return;
            }
            if (mediaStatus === MediaPlayer.EndOfMedia) {
                Qt.callLater(win.advance);
                return;
            }
            if (mediaStatus === MediaPlayer.LoadingMedia) loadStarted = true;
            if (!loadStarted || (mediaStatus !== MediaPlayer.LoadedMedia && mediaStatus !== MediaPlayer.BufferedMedia)) return;
            if (opening && duration > 0) {
                opening = false;
                timeline.open(source, duration, audioTracks.length);
                exportDialog.probe(source);
                win.nextAdd();
            }
            if (audioTracks.length > 0) activeAudioTrack = Math.min(win.pickedTrack, audioTracks.length - 1);
            // Seeking from inside this handler makes the player reload.
            if (pendingMs >= 0) Qt.callLater(takePending);
        }
        function takePending() {
            if (pendingMs < 0) return;
            const ms = pendingMs;
            pendingMs = -1;
            if (pendingPlay) {
                position = ms;
                play();
            } else {
                pause();
                position = ms;
            }
        }
        // ponytail: skips cuts at position-update granularity, so a frame or two
        // of a cut can leak into preview. Export is unaffected.
        onPositionChanged: {
            if (pendingMs >= 0 || opening) return;
            win.playhead = origin + position;
            if (!playing) return;
            const next = timeline.nextPlayable(win.playhead);
            if (next >= timeline.duration) {
                pause();
                win.rolling = false;
                return;
            }
            if (next !== win.playhead || timeline.locate(next).origin !== origin) win.show(next, true);
        }
    }

    // Reads a video's length and tracks before it joins the edit.
    MediaPlayer {
        id: probe
        onMediaStatusChanged: {
            if (mediaStatus === MediaPlayer.LoadedMedia && duration > 0) {
                const u = source, d = duration, n = audioTracks.length;
                Qt.callLater(() => win.added(u, d, n));
            } else if (mediaStatus === MediaPlayer.InvalidMedia) {
                errorBar.text = "Could not open " + win.fileName(source);
                Qt.callLater(() => {
                    probe.source = "";
                    win.nextAdd();
                });
            }
        }
    }
    Connections {
        target: timeline
        function onChanged() { Qt.callLater(win.resync); }
    }

    Timeline { id: timeline; objectName: "timeline" }
    Transcriber { id: transcriber; objectName: "transcriber"; target: win.curSource }
    // Ctrl+Z order across cuts and caption edits.
    History {
        id: history
        objectName: "history"
        timeline: timeline
        captions: transcriber.captions
    }

    FileDialog {
        id: openDialog
        title: "Open video"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["Video (*.mp4 *.mkv *.mov *.webm *.avi *.m4v *.ts)", "All files (*)"]
        onAccepted: win.requestOpen(selectedFiles)
    }
    FileDialog {
        id: addDialog
        title: "Add videos"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["Video (*.mp4 *.mkv *.mov *.webm *.avi *.m4v *.ts)", "All files (*)"]
        onAccepted: win.addVideos(selectedFiles)
    }

    readonly property var audioTrackLabels: player.audioTracks.map((t, i) => {
        const title = t.stringValue(MediaMetaData.Title);
        return title ? title : "Audio " + (i + 1);
    })

    ExportDialog {
        id: exportDialog
        source: timeline.sources.length > 0 ? timeline.sources[0].url : ""
        timeline: timeline
        audioTracks: Math.max(0, ...timeline.sources.map(s => s.audioTracks))
        audioTrackLabels: win.audioTrackLabels
        sourceHeight: {
            const r = player.metaData.value(MediaMetaData.Resolution);
            return r && r.width > 0 && r.height > 0 ? Math.min(r.width, r.height) : 0;
        }
        captions: transcriber.captions
        configFile: transcriber.configFile
        onAboutToOverwrite: {
            player.stop();
            player.source = "";
        }
        onOverwritten: file => win.open(file)
    }

    Settings {
        id: prefs
        location: transcriber.configFile
        category: "player"
        property real volume: 1.0
        property bool muted: false
        // The timeline shows the edit as it plays, without the cut footage.
        property bool hideCuts: true
    }
    function nudgeVolume(by) {
        prefs.volume = Math.min(1, Math.max(0, prefs.volume + by));
        prefs.muted = false;
    }

    // 0-9 jump to 0%-90% of the video.
    Instantiator {
        model: 10
        delegate: Shortcut {
            required property int index
            sequence: index.toString()
            autoRepeat: false
            enabled: win.editing
            onActivated: win.seekTo(timelineBar.displayToTrackMs(Math.round(timelineBar.duration * index / 10)))
        }
    }

    Shortcut { sequence: "Ctrl+O"; enabled: !win.overlayOpen; onActivated: openDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+O"; enabled: win.loaded && !win.overlayOpen; onActivated: addDialog.open() }
    Shortcut { sequence: "Alt+["; enabled: win.editing; onActivated: win.moveClipBy(-1) }
    Shortcut { sequence: "Alt+]"; enabled: win.editing; onActivated: win.moveClipBy(1) }
    Shortcut { sequence: "Ctrl+S"; enabled: win.loaded && !win.overlayOpen; onActivated: exportDialog.open() }
    Shortcut { sequence: "Space"; enabled: win.editing; onActivated: win.togglePlay() }
    Shortcut { sequence: "Left"; enabled: win.editing; onActivated: win.seekBy(-1000) }
    Shortcut { sequence: "Right"; enabled: win.editing; onActivated: win.seekBy(1000) }
    Shortcut { sequence: "Shift+Left"; enabled: win.editing; onActivated: win.seekBy(-5000) }
    Shortcut { sequence: "Shift+Right"; enabled: win.editing; onActivated: win.seekBy(5000) }
    Shortcut { sequence: "Alt+Left"; enabled: win.editing; onActivated: win.seekBy(-200) }
    Shortcut { sequence: "Alt+Right"; enabled: win.editing; onActivated: win.seekBy(200) }
    Shortcut {
        sequence: "Ctrl+Left"
        enabled: win.editing
        onActivated: {
            win.rolling = false;
            player.pause();
            win.seekTo(win.here.origin + exportDialog.stepKeyframe(win.curInfo.url, win.srcMs, -1));
        }
    }
    Shortcut {
        sequence: "Ctrl+Right"
        enabled: win.editing
        onActivated: {
            win.rolling = false;
            player.pause();
            win.seekTo(win.here.origin + exportDialog.stepKeyframe(win.curInfo.url, win.srcMs, 1));
        }
    }
    Shortcut { sequence: "["; enabled: win.editing; onActivated: win.seekTo(timeline.edgeBefore(win.playhead)) }
    Shortcut { sequence: "]"; enabled: win.editing; onActivated: win.seekTo(timeline.edgeAfter(win.playhead)) }
    Shortcut { sequence: "M"; autoRepeat: false; enabled: !win.overlayOpen && !win.typing; onActivated: prefs.muted = !prefs.muted }
    Shortcut { sequence: "Up"; enabled: !win.overlayOpen && !win.typing; onActivated: win.nudgeVolume(0.05) }
    Shortcut { sequence: "Down"; enabled: !win.overlayOpen && !win.typing; onActivated: win.nudgeVolume(-0.05) }
    Shortcut { sequence: "-"; enabled: win.editing; onActivated: win.stepPlaybackSpeed(-1) }
    Shortcut { sequences: ["=", "+"]; enabled: win.editing; onActivated: win.stepPlaybackSpeed(1) }
    Shortcut { sequence: "S"; autoRepeat: false; enabled: win.editing; onActivated: timeline.split(win.playhead) }
    Shortcut { sequence: "Z"; autoRepeat: false; enabled: win.editing; onActivated: timelineBar.toggleZoom() }
    Shortcut { sequence: "C"; autoRepeat: false; enabled: win.editing; onActivated: transcriber.captions.insertAt(win.srcMs, win.curInfo.duration, win.curSource) }
    Shortcut {
        sequence: "Shift+C"
        autoRepeat: false
        enabled: win.editing
        onActivated: {
            const i = transcriber.captions.indexAt(win.srcMs, win.curSource);
            if (i >= 0) transcriber.captions.split(i, win.srcMs);
        }
    }
    Shortcut { sequences: ["X", StandardKey.Delete, "Backspace"]; autoRepeat: false; enabled: win.editing; onActivated: win.removeOrRestore() }
    // Matches omacut's Ctrl+Space / Ctrl+Shift+Space (Alt on macOS) while keeping I / O.
    Shortcut { sequences: win.isMac ? ["Alt+Space", "Ctrl+Space", "I"] : ["Ctrl+Space", "I"]; autoRepeat: false; enabled: win.editing; onActivated: win.trimToPlayhead(true) }
    Shortcut { sequences: win.isMac ? ["Alt+Shift+Space", "Ctrl+Shift+Space", "O"] : ["Ctrl+Shift+Space", "O"]; autoRepeat: false; enabled: win.editing; onActivated: win.trimToPlayhead(false) }
    Shortcut { sequences: [StandardKey.Undo]; enabled: !win.overlayOpen && !win.typing && history.canUndo; onActivated: history.undo() }
    Shortcut { sequences: win.isMac ? ["Ctrl+Shift+Z"] : ["Ctrl+Shift+Z", "Ctrl+Y"]; enabled: !win.overlayOpen && !win.typing && history.canRedo; onActivated: history.redo() }
    Shortcut { sequences: win.isMac ? ["Q", "Ctrl+Q"] : ["Q"]; autoRepeat: false; enabled: !win.overlayOpen && !win.typing; onActivated: win.close() }
    Shortcut { sequence: "?"; autoRepeat: false; enabled: !exportDialog.opened && !win.typing; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Escape"; enabled: win.helpVisible; onActivated: win.helpVisible = false }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        TitleBar {
            Layout.fillWidth: true
            window: win
            fileName: win.loaded ? win.fileName(win.curInfo.url) : ""
            canUndo: history.canUndo
            canRedo: history.canRedo
            canExport: win.loaded
            canAdd: win.loaded
            onAddFile: addDialog.open()
            onUndo: history.undo()
            onRedo: history.redo()
            onToggleHelp: win.helpVisible = !win.helpVisible
            onOpenFile: openDialog.open()
            onExportFile: exportDialog.open()
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 16
                spacing: 0

                // Viewer: diagonal stripes behind the letterboxed video.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 2
                    color: Theme.stripeA
                    clip: true

                    Canvas {
                        anchors.fill: parent
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                        onPaint: {
                            const g = getContext("2d");
                            g.fillStyle = Theme.stripeA;
                            g.fillRect(0, 0, width, height);
                            g.fillStyle = Theme.stripeB;
                            // 135deg stripes, 10px each (14.14px along the axes).
                            const step = 20 * Math.SQRT2, band = 10 * Math.SQRT2;
                            for (let x = -height; x < width + height; x += step) {
                                g.beginPath();
                                g.moveTo(x, 0);
                                g.lineTo(x + band, 0);
                                g.lineTo(x + band - height, height);
                                g.lineTo(x - height, height);
                                g.closePath();
                                g.fill();
                            }
                        }
                    }
                    VideoOutput {
                        id: video
                        anchors.fill: parent
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: !win.loaded
                        text: "DROP A VIDEO HERE  ·  CTRL+O"
                        color: Theme.frameLabel
                        font.family: Theme.mono
                        font.pixelSize: 11
                        font.letterSpacing: 0.44
                    }
                    Rectangle {
                        id: overlay
                        readonly property rect area: video.contentRect.width > 0 ? video.contentRect
                                                     : Qt.rect(0, 0, parent.width, parent.height)
                        readonly property string line: transcriber.captions.revision >= 0
                                                       ? transcriber.captions.textAt(win.srcMs, win.curSource) : ""
                        readonly property int speaker: transcriber.captions.revision >= 0
                                                       ? transcriber.captions.speakerAt(win.srcMs, win.curSource) : 0
                        function esc(s) { return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;"); }
                        visible: line !== ""
                        width: Math.min(overlayText.implicitWidth, area.width - 80) + 32
                        height: overlayText.implicitHeight + 16
                        x: area.x + (area.width - width) / 2
                        y: area.y + area.height * 0.93 - height
                        radius: 3
                        color: "#B8000000"
                        Text {
                            id: overlayText
                            anchors.centerIn: parent
                            width: Math.min(implicitWidth, overlay.area.width - 80)
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            textFormat: Text.StyledText
                            color: Theme.textBright
                            font.family: Theme.sans
                            // 24 px on the design's ~600 px tall frame.
                            font.pixelSize: Math.max(14, overlay.area.height * 0.04)
                            font.weight: Font.DemiBold
                            text: overlay.line === "" ? "" : overlay.speaker > 0
                                  ? "<font color=\"" + Theme.speaker(Theme.speakerInk, overlay.speaker) + "\">"
                                    + overlay.esc(transcriber.captions.speakers[overlay.speaker - 1] || "")
                                    + "</font>&nbsp;&nbsp;" + overlay.esc(overlay.line)
                                  : overlay.esc(overlay.line)
                        }
                    }
                    Text {
                        id: errorBar
                        visible: text !== ""
                        anchors.top: parent.top
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.topMargin: 12
                        width: Math.min(implicitWidth, parent.width - 32)
                        padding: 8
                        wrapMode: Text.Wrap
                        color: Theme.errorText
                        font.family: Theme.mono
                        font.pixelSize: 12
                        Rectangle {
                            z: -1
                            anchors.fill: parent
                            radius: Theme.radius
                            color: Theme.errorBg
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: win.loaded
                        onClicked: win.togglePlay()
                    }
                    DropArea {
                        id: viewerDrop
                        anchors.fill: parent
                        keys: ["text/uri-list"]
                        onDropped: drop => { if (drop.hasUrls) win.requestOpen(drop.urls); }
                        DropHint {
                            anchors.fill: parent
                            visible: viewerDrop.containsDrag
                            label: win.loaded ? "OPEN  ·  REPLACES TIMELINE" : "OPEN VIDEO"
                            note: win.loaded ? "Drop on the timeline to add instead" : ""
                        }
                    }
                }

                // Transport: time + speed | -5s play +5s | track, volume, kept length.
                Item {
                    id: transport
                    Layout.fillWidth: true
                    implicitHeight: 56
                    enabled: win.loaded

                    Row {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: win.fmt(timelineBar.trackToDisplayMs(win.playhead))
                            color: Theme.text
                            font.family: Theme.mono
                            font.pixelSize: 12
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "/ " + win.fmt(timelineBar.hideCuts ? timeline.keptDuration : timeline.duration)
                            color: Theme.faint
                            font.family: Theme.mono
                            font.pixelSize: 12
                        }
                        Rectangle {
                            id: speedBar
                            visible: transport.width >= 820
                            anchors.verticalCenter: parent.verticalCenter
                            width: speedRow.implicitWidth + 2
                            height: 22
                            radius: Theme.radius
                            color: Theme.divider
                            clip: true

                            Row {
                                id: speedRow
                                anchors.centerIn: parent
                                spacing: 0
                                Repeater {
                                    model: win.playbackSpeeds
                                    delegate: Rectangle {
                                        id: speedSeg
                                        required property real modelData
                                        required property int index
                                        readonly property bool active: win.playbackSpeed === modelData
                                        width: speedLabel.implicitWidth + 8
                                        height: 20
                                        color: active ? Theme.accent : (segHover.hovered ? Theme.fieldHover : Theme.field)
                                        Rectangle {
                                            visible: speedSeg.index > 0 && !speedSeg.active && win.playbackSpeed !== win.playbackSpeeds[speedSeg.index - 1]
                                            anchors.left: parent.left
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            width: 1
                                            color: Theme.divider
                                        }
                                        Text {
                                            id: speedLabel
                                            anchors.centerIn: parent
                                            text: speedSeg.modelData + "x"
                                            color: speedSeg.active ? Theme.textBright : (segHover.hovered ? Theme.text : Theme.textDim)
                                            font.family: Theme.mono
                                            font.pixelSize: 10
                                            font.weight: speedSeg.active ? Font.DemiBold : Font.Normal
                                        }
                                        HoverHandler { id: segHover; cursorShape: Qt.PointingHandCursor }
                                        TapHandler { onTapped: win.playbackSpeed = speedSeg.modelData }
                                    }
                                }
                            }
                        }
                        Btn {
                            visible: !speedBar.visible && win.playbackSpeed !== 1.0
                            kind: "ghost"
                            mono: true
                            text: win.playbackSpeed + "x"
                            implicitHeight: 24
                            anchors.verticalCenter: parent.verticalCenter
                            onClicked: win.playbackSpeed = 1.0
                        }
                    }

                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Btn {
                            kind: "ghost"
                            mono: true
                            text: "−5s"
                            implicitHeight: 32
                            anchors.verticalCenter: parent.verticalCenter
                            onClicked: win.seekBy(-5000)
                        }
                        Rectangle {
                            width: 38
                            height: 38
                            radius: Theme.radius
                            color: playArea.containsMouse ? Theme.accentHover : Theme.accent
                            Canvas {
                                id: playIcon
                                anchors.fill: parent
                                property bool playing: win.rolling
                                onPlayingChanged: requestPaint()
                                onPaint: {
                                    const g = getContext("2d");
                                    g.clearRect(0, 0, width, height);
                                    g.fillStyle = "#FFFFFF";
                                    if (playing) {
                                        g.fillRect(13, 12.5, 4, 13);
                                        g.fillRect(21, 12.5, 4, 13);
                                    } else {
                                        g.beginPath();
                                        g.moveTo(15, 12);
                                        g.lineTo(27, 19);
                                        g.lineTo(15, 26);
                                        g.closePath();
                                        g.fill();
                                    }
                                }
                            }
                            MouseArea {
                                id: playArea
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: win.togglePlay()
                            }
                        }
                        Btn {
                            kind: "ghost"
                            mono: true
                            text: "+5s"
                            implicitHeight: 32
                            anchors.verticalCenter: parent.verticalCenter
                            onClicked: win.seekBy(5000)
                        }
                    }

                    Row {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        Select {
                            id: trackBox
                            visible: player.audioTracks.length > 1
                            width: 104
                            implicitHeight: 28
                            anchors.verticalCenter: parent.verticalCenter
                            model: win.audioTrackLabels
                            currentIndex: player.activeAudioTrack
                            onActivated: index => {
                                player.activeAudioTrack = index;
                                win.pickedTrack = index;
                                win.waveTrack = index;
                            }
                        }
                        Btn {
                            kind: "ghost"
                            mono: true
                            text: prefs.muted ? "Muted" : "Vol"
                            anchors.verticalCenter: parent.verticalCenter
                            onClicked: prefs.muted = !prefs.muted
                        }
                        Slider {
                            id: volume
                            width: 84
                            anchors.verticalCenter: parent.verticalCenter
                            focusPolicy: Qt.NoFocus
                            from: 0
                            to: 1
                            value: prefs.volume
                            opacity: prefs.muted ? 0.4 : 1
                            onMoved: {
                                prefs.volume = value;
                                prefs.muted = false;
                            }
                            background: Rectangle {
                                x: volume.leftPadding
                                y: volume.topPadding + volume.availableHeight / 2 - height / 2
                                width: volume.availableWidth
                                height: 3
                                radius: 1.5
                                color: Theme.field
                                Rectangle {
                                    width: volume.visualPosition * parent.width
                                    height: parent.height
                                    radius: 1.5
                                    color: Theme.accent
                                }
                            }
                            handle: Rectangle {
                                x: volume.leftPadding + volume.visualPosition * (volume.availableWidth - width)
                                y: volume.topPadding + volume.availableHeight / 2 - height / 2
                                width: 10
                                height: 10
                                radius: 5
                                color: Theme.textBright
                            }
                        }
                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Text {
                                text: "Keeping"
                                color: Theme.muted
                                font.family: Theme.mono
                                font.pixelSize: 12
                            }
                            Text {
                                text: win.fmt(timeline.keptDuration)
                                color: Theme.textDim
                                font.family: Theme.mono
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }

            CaptionsPanel {
                Layout.fillHeight: true
                Layout.preferredWidth: 340
                visible: win.loaded
                transcriber: transcriber
                source: win.curInfo.url
                sourceIndex: win.curSource
                trackCount: Math.max(0, win.curInfo.audioTracks)
                position: win.srcMs
                duration: win.curInfo.duration
                playing: win.rolling
                onSeek: (source, ms) => {
                    const t = timeline.trackOf(source, ms);
                    if (t >= 0) win.seekTo(t);
                }
                onTrackPicked: track => win.waveTrack = track
            }
        }

        // Timeline across the full width.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: timelineBar.implicitHeight + 22 + timelineTools.height
            color: Theme.timelineBg
            Rectangle { width: parent.width; height: 1; color: Theme.divider }

            // Videos dropped here join the edit instead of replacing it.
            DropArea {
                id: timelineDrop
                anchors.fill: parent
                keys: ["text/uri-list"]
                onDropped: drop => { if (drop.hasUrls) win.addVideos(drop.urls); }
            }

            Row {
                id: timelineTools
                anchors.right: parent.right
                anchors.rightMargin: 12
                y: 4
                height: 26
                spacing: 4
                enabled: win.loaded
                Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Hide cuts"
                    font.pixelSize: 11
                    checked: prefs.hideCuts
                    onToggled: prefs.hideCuts = checked
                }
                Item { width: 10; height: 1 }
                Btn {
                    kind: "ghost"
                    mono: true
                    text: "−"
                    implicitHeight: 22
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: timelineBar.zoom > 1
                    onClicked: timelineBar.zoomTo(timelineBar.zoom / 2)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 44
                    horizontalAlignment: Text.AlignHCenter
                    text: (timelineBar.zoom < 10 ? timelineBar.zoom.toFixed(1) : Math.round(timelineBar.zoom)) + "x"
                    color: Theme.textDim
                    font.family: Theme.mono
                    font.pixelSize: 11
                }
                Btn {
                    kind: "ghost"
                    mono: true
                    text: "+"
                    implicitHeight: 22
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: timelineBar.zoom < timelineBar.maxZoom
                    onClicked: timelineBar.zoomTo(timelineBar.zoom * 2)
                }
                Btn {
                    kind: "ghost"
                    mono: true
                    text: "Fit"
                    implicitHeight: 22
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: timelineBar.zoom > 1
                    onClicked: timelineBar.zoomTo(1)
                }
            }

            TimelineBar {
                id: timelineBar
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.topMargin: 8 + timelineTools.height
                anchors.bottomMargin: 14
                enabled: win.loaded
                timeline: timeline
                position: win.playhead
                audioTrack: win.waveTrack
                hideCuts: prefs.hideCuts
                captions: transcriber.captions
                keyframes: exportDialog.keyframes
                onSeek: ms => win.seekTo(ms)
            }
            DropHint {
                anchors.fill: parent
                visible: timelineDrop.containsDrag
                label: win.loaded ? "ADD TO TIMELINE" : "OPEN VIDEO"
                note: win.loaded ? "Goes after the clip under the playhead" : ""
            }
        }
    }

    // Drag-over highlight naming what a drop on this zone does.
    component DropHint: Rectangle {
        id: hint
        property string label
        property string note
        color: Theme.accentRow
        border.width: 2
        border.color: Theme.accent
        radius: Theme.radius
        Rectangle {
            anchors.centerIn: parent
            width: hintText.implicitWidth + 28
            height: hintText.implicitHeight + 16
            radius: Theme.radius
            color: Theme.panel
            Column {
                id: hintText
                anchors.centerIn: parent
                spacing: 4
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: hint.label
                    color: Theme.textBright
                    font.family: Theme.mono
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.44
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: hint.note !== ""
                    text: hint.note
                    color: Theme.textDim
                    font.family: Theme.sans
                    font.pixelSize: 12
                }
            }
        }
    }

    // Asks before an action that throws away the edit (see askFirst).
    Popup {
        id: confirm
        objectName: "confirmDialog"
        property string heading
        property string message
        property string action
        property var go: null

        modal: true
        anchors.centerIn: Overlay.overlay
        width: 420
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.panel
            radius: 8
            border.color: Theme.divider
        }
        onClosed: go = null

        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: confirm.heading
                color: Theme.text
                font.family: Theme.sans
                font.pixelSize: 15
                font.weight: Font.DemiBold
            }
            Text {
                Layout.fillWidth: true
                text: confirm.message
                wrapMode: Text.Wrap
                color: Theme.textBody
                font.family: Theme.sans
                font.pixelSize: 13
            }
            RowLayout {
                Layout.topMargin: 4
                spacing: 8
                Item { Layout.fillWidth: true }
                Btn { kind: "ghost"; text: "Cancel"; onClicked: confirm.close() }
                Btn {
                    objectName: "confirmAction"
                    primary: true
                    text: confirm.action
                    onClicked: {
                        const go = confirm.go;
                        confirm.close();
                        if (go) go();
                    }
                }
            }
        }
    }

    // Keyboard shortcuts quick reference (toggled by ? or the title bar button).
    Rectangle {
        id: helpOverlay
        objectName: "helpOverlay"
        visible: win.helpVisible
        anchors.fill: parent
        z: 10
        color: "#99000000"

        MouseArea {
            anchors.fill: parent
            onClicked: win.helpVisible = false
        }

        Rectangle {
            anchors.centerIn: parent
            width: helpColumn.width + 56
            height: helpColumn.height + 44
            radius: 8
            color: Theme.panel
            border.width: 1
            border.color: Theme.outline

            MouseArea { anchors.fill: parent }

            Column {
                id: helpColumn
                anchors.centerIn: parent
                spacing: 6

                Text {
                    text: "Keyboard shortcuts"
                    color: Theme.text
                    font.family: Theme.sans
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    bottomPadding: 8
                }

                Repeater {
                    model: [
                        { keys: "Space", action: "Play / pause" },
                        { keys: "0–9", action: "Jump to 0%–90% of the timeline" },
                        { keys: "← / →", action: "Move playhead 1 s" },
                        { keys: win.isMac ? "⇧← / ⇧→" : "Shift ← / →", action: "Move playhead 5 s" },
                        { keys: win.isMac ? "⌥← / ⌥→" : "Alt ← / →", action: "Move playhead 0.2 s" },
                        { keys: win.isMac ? "⌘← / ⌘→" : "Ctrl ← / →", action: "Previous / next keyframe" },
                        { keys: "[ / ]", action: "Previous / next clip edge" },
                        { keys: "S", action: "Split clip at playhead" },
                        { keys: win.isMac ? "⌥[ / ⌥]" : "Alt [ / ]", action: "Move clip earlier / later (or hold and drag it)" },
                        { keys: win.isMac ? "X / ⌫" : "X / Del / ⌫", action: "Remove clip or restore cut" },
                        { keys: win.isMac ? "⌥Space / I" : "Ctrl Space / I", action: "Clip start to playhead" },
                        { keys: win.isMac ? "⇧⌥Space / O" : "Ctrl Shift Space / O", action: "Clip end to playhead" },
                        { keys: win.isMac ? "⌘Z" : "Ctrl Z", action: win.isMac ? "Undo (⇧⌘Z redo)" : "Undo (Ctrl Shift Z / Ctrl Y redo)" },
                        { keys: "Z", action: "Zoom timeline (Ctrl+wheel zoom, wheel scroll)" },
                        { keys: "C", action: "Add caption at playhead" },
                        { keys: win.isMac ? "⇧C" : "Shift C", action: "Split caption at playhead" },
                        { keys: "M", action: "Mute / unmute (↑ / ↓ volume)" },
                        { keys: "- / +", action: "Slower / faster playback" },
                        { keys: win.isMac ? "⌘O" : "Ctrl O", action: "Open videos" },
                        { keys: win.isMac ? "⇧⌘O" : "Ctrl Shift O", action: "Add videos after the clip under the playhead" },
                        { keys: win.isMac ? "⌘S" : "Ctrl S", action: "Export" },
                        { keys: win.isMac ? "⌘Q / Q" : "Q", action: "Quit" },
                        { keys: "?", action: "Show these shortcuts" }
                    ]
                    delegate: Row {
                        required property var modelData
                        spacing: 18
                        Text {
                            width: 148
                            horizontalAlignment: Text.AlignRight
                            text: modelData.keys
                            color: Theme.accent
                            font.family: Theme.mono
                            font.pixelSize: 12
                        }
                        Text {
                            text: modelData.action
                            color: Theme.textSoft
                            font.family: Theme.sans
                            font.pixelSize: 13
                        }
                    }
                }
            }
        }
    }

    // Resize grips along the edges of the frameless window.
    component Grip: MouseArea {
        required property int edges
        hoverEnabled: true
        onPressed: win.startSystemResize(edges)
    }
    Grip { edges: Qt.LeftEdge; anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 5; cursorShape: Qt.SizeHorCursor }
    Grip { edges: Qt.RightEdge; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 5; cursorShape: Qt.SizeHorCursor }
    Grip { edges: Qt.TopEdge; anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; height: 4; cursorShape: Qt.SizeVerCursor }
    Grip { edges: Qt.BottomEdge; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; height: 5; cursorShape: Qt.SizeVerCursor }
    Grip { edges: Qt.LeftEdge | Qt.TopEdge; anchors.left: parent.left; anchors.top: parent.top; width: 8; height: 8; cursorShape: Qt.SizeFDiagCursor }
    Grip { edges: Qt.RightEdge | Qt.BottomEdge; anchors.right: parent.right; anchors.bottom: parent.bottom; width: 10; height: 10; cursorShape: Qt.SizeFDiagCursor }
    Grip { edges: Qt.RightEdge | Qt.TopEdge; anchors.right: parent.right; anchors.top: parent.top; width: 8; height: 8; cursorShape: Qt.SizeBDiagCursor }
    Grip { edges: Qt.LeftEdge | Qt.BottomEdge; anchors.left: parent.left; anchors.bottom: parent.bottom; width: 10; height: 10; cursorShape: Qt.SizeBDiagCursor }
}
