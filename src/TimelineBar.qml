pragma ComponentBehavior: Bound
import QtQuick
import Physicscut

// Ruler, waveform row and caption lane over the source duration.
// Waveform row: click or drag to scrub, drag a blue clip edge to trim,
// double-click to split or restore; cut parts are shaded. Caption lane:
// click to jump, drag edges or body to retime, double-click to add.
// Ctrl+wheel zooms around the cursor, wheel scrolls, toggleZoom() flips
// between the whole file and the last zoom.
Item {
    id: bar

    required property Timeline timeline
    required property real position
    property url source
    property int audioTrack: 0
    property CaptionList captions: null
    property var keyframes: []
    signal seek(real ms)

    readonly property real duration: Math.max(1, timeline.duration)
    // Visible window: viewMs from viewStart fill the width.
    property real zoom: 1
    property real viewStart: 0
    property real lastZoom: 8
    readonly property real viewMs: duration / zoom
    readonly property real maxZoom: Math.max(1, duration / 1000)
    readonly property real rulerH: 18
    readonly property real waveH: 72
    readonly property real laneH: captions !== null ? 30 : 0
    readonly property real handleW: 8
    property int hovered: -1

    implicitHeight: rulerH + waveH + (laneH > 0 ? laneH + 6 : 0)

    function xOf(ms) { return (ms - viewStart) / viewMs * width; }
    function msAt(x) { return Math.round(Math.min(Math.max(0, viewStart + x / width * viewMs), timeline.duration)); }
    function clampStart(ms) { return Math.min(Math.max(0, ms), duration - viewMs); }
    // Keeps the time under x in place.
    function zoomAt(z, x) {
        const at = viewStart + x / width * viewMs;
        zoom = Math.min(Math.max(1, z), maxZoom);
        viewStart = clampStart(at - x / width * viewMs);
    }
    function toggleZoom() {
        if (zoom > 1) {
            lastZoom = zoom;
            zoom = 1;
            viewStart = 0;
        } else {
            zoom = Math.min(lastZoom, maxZoom);
            viewStart = clampStart(position - viewMs / 2);
        }
    }
    onDurationChanged: {
        zoom = 1;
        viewStart = 0;
    }
    // Page along when the playhead leaves the view.
    onPositionChanged: {
        if (position < viewStart || position > viewStart + viewMs)
            viewStart = clampStart(position - viewMs * 0.1);
    }
    function clock(ms) {
        const s = Math.round(ms / 1000);
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
    }
    function fmt(ms) {
        const t = Math.max(0, Math.round(ms / 10));
        const cs = t % 100, s = Math.floor(t / 100) % 60, m = Math.floor(t / 6000);
        return m + ":" + String(s).padStart(2, "0") + "." + String(cs).padStart(2, "0");
    }

    // Major tick spacing: the first step leaving ~90 px between labels.
    readonly property real majorMs: {
        const steps = [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600];
        for (const s of steps) {
            if (s * 1000 / viewMs * width >= 90) return s * 1000;
        }
        return 3600000;
    }

    // {i, start} for the clip edge under x, or null. At a seam the left half
    // grabs the left clip's end.
    function handleAt(x) {
        const clips = timeline.clips;
        for (let i = 0; i < clips.length; i++) {
            const x0 = xOf(clips[i].start), x1 = xOf(clips[i].end);
            if (x >= x0 - 2 && x <= x0 + handleW) return { i: i, start: true };
            if (x >= x1 - handleW && x <= x1 + 2) return { i: i, start: false };
        }
        return null;
    }

    // Seam where two clips touch, within a few px of x.
    function seamAt(x) {
        const clips = timeline.clips;
        for (let i = 1; i < clips.length; i++) {
            if (clips[i].start === clips[i - 1].end && Math.abs(xOf(clips[i].start) - x) <= 6)
                return clips[i].start;
        }
        return -1;
    }

    // Ruler.
    Item {
        id: ruler
        width: bar.width
        height: bar.rulerH
        clip: true
        // Only the ticks in view, numbered from the first one left of it.
        Repeater {
            // Minor ticks every tenth of a major step; the half-way one taller.
            model: Math.ceil(bar.viewMs / (bar.majorMs / 10)) + 2
            delegate: Rectangle {
                required property int index
                readonly property int n: Math.floor(bar.viewStart / (bar.majorMs / 10)) + index
                visible: n % 10 !== 0
                x: bar.xOf(n * bar.majorMs / 10)
                y: ruler.height - height
                width: 1
                height: n % 5 === 0 ? 6 : 3
                color: Theme.tickMinor
            }
        }
        Repeater {
            model: Math.ceil(bar.viewMs / bar.majorMs) + 2
            delegate: Row {
                id: major
                required property int index
                readonly property int n: Math.floor(bar.viewStart / bar.majorMs) + index
                x: bar.xOf(n * bar.majorMs)
                spacing: 5
                Rectangle { width: 1; height: 6; color: Theme.tickMajor }
                Text {
                    text: bar.clock(major.n * bar.majorMs)
                    color: Theme.faint
                    font.family: Theme.mono
                    font.pixelSize: 10
                }
            }
        }
    }

    // Waveform row.
    Rectangle {
        id: track
        y: bar.rulerH
        width: bar.width
        height: bar.waveH
        z: 1  // above the MouseArea; only the x button takes clicks
        radius: 2
        color: Theme.waveBg
        clip: true

        // Caption spans, tinted by speaker.
        Repeater {
            model: bar.captions
            delegate: Rectangle {
                id: region
                required property real start
                required property real end
                required property int speaker
                readonly property bool on: bar.position >= start && bar.position < end
                readonly property int tone: speaker > 0 ? speaker : 1
                x: bar.xOf(start)
                width: Math.max(1, bar.xOf(end) - x)
                height: track.height
                color: speaker > 0 ? Theme.speaker(on ? Theme.speakerRegionOn : Theme.speakerRegion, tone)
                                   : on ? "#14FFFFFF" : "#08FFFFFF"
                Rectangle {
                    width: 1
                    height: parent.height
                    color: region.speaker > 0 ? Theme.speaker(region.on ? Theme.speakerEdgeOn : Theme.speakerEdge, region.tone) : "#22FFFFFF"
                }
                Rectangle {
                    x: parent.width - 1
                    width: 1
                    height: parent.height
                    color: region.speaker > 0 ? Theme.speaker(region.on ? Theme.speakerEdgeOn : Theme.speakerEdge, region.tone) : "#22FFFFFF"
                }
            }
        }

        Rectangle {
            y: track.height / 2
            width: track.width
            height: 1
            color: Theme.waveMid
        }

        Waveform {
            anchors.fill: parent
            anchors.topMargin: 2
            anchors.bottomMargin: 2
            source: bar.source
            track: bar.audioTrack
            duration: bar.viewMs
            viewStart: bar.viewStart
            playhead: bar.position
            color: Theme.wave
            playedColor: Theme.played
        }

        // Keyframe tick markers along the bottom edge of the waveform track.
        Canvas {
            id: keyframeTicks
            anchors.fill: parent
            visible: bar.keyframes && bar.keyframes.length > 0
            readonly property var keys: bar.keyframes
            readonly property real vStart: bar.viewStart
            readonly property real vMs: bar.viewMs
            onKeysChanged: requestPaint()
            onVStartChanged: requestPaint()
            onVMsChanged: requestPaint()
            onWidthChanged: requestPaint()
            onPaint: {
                const g = getContext("2d");
                g.clearRect(0, 0, width, height);
                if (!keys || keys.length === 0 || width <= 0 || vMs <= 0) return;
                g.fillStyle = "rgba(255, 255, 255, 0.35)";
                let lastX = -10;
                for (let i = 0; i < keys.length; i++) {
                    const ms = keys[i];
                    if (ms < vStart) continue;
                    if (ms > vStart + vMs) break;
                    const x = Math.round((ms - vStart) / vMs * width);
                    if (x - lastX < 4) continue;
                    lastX = x;
                    g.fillRect(x, height - 5, 1, 5);
                }
            }
        }

        // Cut-out parts: shade everything between kept clips.
        Repeater {
            model: {
                const clips = bar.timeline.clips;
                const gaps = [];
                let from = 0;
                for (const c of clips) {
                    if (c.start > from) gaps.push({ start: from, end: c.start });
                    from = c.end;
                }
                if (from < bar.timeline.duration) gaps.push({ start: from, end: bar.timeline.duration });
                return gaps;
            }
            delegate: Rectangle {
                required property var modelData
                x: bar.xOf(modelData.start)
                width: Math.max(1, bar.xOf(modelData.end) - x)
                height: track.height
                color: Theme.cutShade
            }
        }

        // Clip edges: the trim handles.
        Repeater {
            model: bar.timeline.clips
            delegate: Item {
                id: clipItem
                required property var modelData
                required property int index
                x: bar.xOf(modelData.start)
                width: Math.max(1, bar.xOf(modelData.end) - x)
                height: track.height
                readonly property bool whole: modelData.start === 0 && modelData.end === bar.timeline.duration

                Rectangle {
                    visible: !clipItem.whole
                    width: 2
                    height: parent.height
                    color: Theme.accent
                }
                Rectangle {
                    visible: !clipItem.whole
                    x: parent.width - width
                    width: 2
                    height: parent.height
                    color: Theme.accent
                }
                Rectangle {
                    visible: bar.hovered === clipItem.index && clipItem.width > 48
                    x: parent.width - width - bar.handleW - 4
                    y: 4
                    z: 3
                    width: 18
                    height: 18
                    radius: Theme.radius
                    color: removeArea.containsMouse ? Theme.accent : Theme.field
                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        font.pixelSize: 14
                        color: Theme.textBright
                    }
                    MouseArea {
                        id: removeArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: bar.timeline.remove(clipItem.index)
                    }
                }
            }
        }
    }

    // Caption lane: click to jump, drag edges to retime or the body to move,
    // double-click free space to add.
    Item {
        id: lane
        visible: bar.laneH > 0
        y: bar.rulerH + bar.waveH + 6
        width: bar.width
        height: bar.laneH
        z: 1
        clip: true

        Text {
            anchors.centerIn: parent
            visible: bar.captions !== null && bar.captions.count === 0
            text: "Double-click here or press C to add a caption"
            color: Theme.faint
            font.family: Theme.sans
            font.pixelSize: 11
        }
        MouseArea {
            anchors.fill: parent
            onDoubleClicked: mouse => {
                const at = bar.msAt(mouse.x);
                if (bar.captions.insertAt(at, bar.timeline.duration) >= 0) bar.seek(at);
            }
        }

        Repeater {
            model: bar.captions
            delegate: Rectangle {
                id: block
                required property int index
                required property real start
                required property real end
                required property string text
                required property int speaker

                readonly property bool on: bar.position >= start && bar.position < end
                readonly property color ink: speaker > 0 ? Theme.speaker(Theme.speakerInk, speaker) : Theme.textDim
                x: bar.xOf(start)
                width: Math.max(2, bar.xOf(end) - x - 2)
                height: lane.height
                radius: 2
                opacity: bar.timeline.clipAt(start) >= 0 || bar.timeline.clipAt(end - 1) >= 0 ? 1 : 0.35
                color: on ? ink : speaker > 0 ? Theme.speaker(Theme.speakerBg, speaker) : Theme.field
                border.color: on || drag.pressed ? Theme.textBright : "transparent"
                border.width: 1
                clip: true

                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 4
                    visible: block.width > 18
                    text: block.text === "" ? "…" : block.text
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                    color: block.on ? "#1A1A1A" : block.ink
                    font.family: Theme.sans
                    font.pixelSize: 11
                }
                MouseArea {
                    id: drag
                    anchors.fill: parent
                    hoverEnabled: true
                    // Right-click deletes; works on blocks too thin for the x.
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    // 0 moves the block, 1 drags its start, 2 its end.
                    property int mode: 0
                    property real pressX: 0
                    property real fromStart: 0
                    property real fromEnd: 0
                    property bool moved: false
                    // Until the drag first changes something, so it records once.
                    property bool first: true

                    // Tiny blocks only grow from the end, so they stay grabbable.
                    function edgeAt(x) {
                        if (block.width < 16) return 2;
                        return x <= 6 ? 1 : x >= block.width - 6 ? 2 : 0;
                    }
                    cursorShape: pressed && mode === 0 ? Qt.ClosedHandCursor
                                 : edgeAt(mouseX) !== 0 ? Qt.SizeHorCursor : Qt.OpenHandCursor

                    onPressed: mouse => {
                        if (mouse.button === Qt.RightButton) {
                            bar.captions.remove(block.index);
                            return;
                        }
                        mode = edgeAt(mouse.x);
                        pressX = mapToItem(lane, mouse.x, 0).x;
                        fromStart = block.start;
                        fromEnd = block.end;
                        moved = false;
                        first = true;
                    }
                    onPositionChanged: mouse => {
                        if (!(pressedButtons & Qt.LeftButton)) return;
                        // Lane coordinates: the block itself moves under the cursor.
                        const dx = mapToItem(lane, mouse.x, 0).x - pressX;
                        if (!moved && Math.abs(dx) < 3) return;
                        moved = true;
                        const dms = Math.round(dx / lane.width * bar.viewMs);
                        const limit = bar.timeline.duration;
                        let did = false;
                        if (mode === 0) did = bar.captions.shift(block.index, fromStart + dms, limit, first);
                        else if (mode === 1) did = bar.captions.retime(block.index, fromStart + dms, block.end, limit, first);
                        else did = bar.captions.retime(block.index, block.start, fromEnd + dms, limit, first);
                        if (did) first = false;
                        bar.seek(mode === 2 ? block.end - 1 : block.start);
                    }
                    onClicked: mouse => { if (mouse.button === Qt.LeftButton && !moved) bar.seek(block.start); }
                }
                // Delete button, clear of the 6 px resize edge.
                Rectangle {
                    visible: (drag.containsMouse || removeCaption.containsMouse) && !drag.pressed && block.width > 40
                    x: block.width - width - 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    radius: 2
                    color: removeCaption.containsMouse ? Theme.closeHover : "#B3141414"
                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        color: Theme.textBright
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: removeCaption
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: bar.captions.remove(block.index)
                    }
                }
            }
        }
    }

    // Which part of the file is in view.
    Rectangle {
        visible: bar.zoom > 1
        y: bar.height + 5
        width: bar.width
        height: 3
        radius: 1.5
        color: Theme.field
        Rectangle {
            x: bar.viewStart / bar.duration * parent.width
            width: Math.max(8, parent.width / bar.zoom)
            height: parent.height
            radius: parent.radius
            color: Theme.faint
        }
    }

    WheelHandler {
        target: null
        onWheel: event => {
            if (event.modifiers & Qt.ControlModifier) {
                bar.zoomAt(bar.zoom * Math.pow(2, event.angleDelta.y / 240), point.position.x);
            } else {
                const steps = (event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y) / 120;
                bar.viewStart = bar.clampStart(bar.viewStart - steps * bar.viewMs / 8);
            }
        }
    }

    // Playhead with its time label.
    Item {
        visible: bar.position >= bar.viewStart && bar.position <= bar.viewStart + bar.viewMs
        x: bar.xOf(bar.position)
        z: 4
        width: 0
        height: bar.height + 4
        Rectangle {
            x: -0.75
            y: 14
            width: 1.5
            height: parent.height - 14
            color: Theme.accent
        }
        Rectangle {
            id: headTag
            // Centred on the line, but kept inside the timeline at the ends.
            x: Math.max(-bar.xOf(bar.position), Math.min(-width / 2, bar.width - bar.xOf(bar.position) - width))
            width: headLabel.implicitWidth + 10
            height: headLabel.implicitHeight + 4
            radius: 2
            color: Theme.accent
            Text {
                id: headLabel
                anchors.centerIn: parent
                text: bar.fmt(bar.position)
                color: Theme.textBright
                font.family: Theme.mono
                font.pixelSize: 10
                font.weight: Font.Medium
            }
        }
    }

    HoverHandler {
        id: hover
        readonly property bool inTrack: point.position.y >= bar.rulerH && point.position.y < bar.rulerH + bar.waveH
        cursorShape: inTrack && bar.handleAt(point.position.x) ? Qt.SizeHorCursor : Qt.ArrowCursor
        onPointChanged: bar.hovered = hovered && inTrack ? bar.timeline.clipAt(bar.msAt(point.position.x)) : -1
        onHoveredChanged: if (!hovered) bar.hovered = -1
    }

    // Ruler and waveform row: scrub, trim, split.
    MouseArea {
        width: bar.width
        height: bar.rulerH + bar.waveH
        property var grab: null
        property bool first: false
        // Playhead at press time; the live one follows the dragged edge.
        property real snapMs: 0

        function snap(x) {
            return Math.abs(x - bar.xOf(snapMs)) <= 8 ? Math.round(snapMs) : bar.msAt(x);
        }
        function dragTo(x) {
            if (!grab) {
                bar.seek(bar.msAt(x));
                return;
            }
            if (bar.timeline.trim(grab.i, grab.start, snap(x), first))
                first = false;
            const c = bar.timeline.clips[grab.i];
            if (c) bar.seek(grab.start ? c.start : c.end - 1);
        }

        onPressed: mouse => {
            grab = mouse.y >= bar.rulerH ? bar.handleAt(mouse.x) : null;
            first = true;
            snapMs = bar.position;
            if (!grab) dragTo(mouse.x);
        }
        onPositionChanged: mouse => dragTo(mouse.x)
        onReleased: grab = null
        onDoubleClicked: mouse => {
            const seam = bar.seamAt(mouse.x);
            if (seam >= 0) {
                bar.timeline.fillGap(seam);
                return;
            }
            const t = bar.msAt(mouse.x);
            if (bar.timeline.clipAt(t) >= 0) bar.timeline.split(t);
            else bar.timeline.fillGap(t);
        }
    }
}
