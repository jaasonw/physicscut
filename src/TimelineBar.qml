pragma ComponentBehavior: Bound
import QtQuick
import Physicscut

// Ruler, filmstrip row and caption lane over the track (see Edit): each video
// laid out whole, its clips framed over their own footage and the cut parts
// dimmed between them. Filmstrip row: click or drag to scrub, drag a blue clip
// edge to trim, double-click to split or restore, hold a clip then drag it to
// reorder; the waveform of audioTrack sits over the frames. Caption lane:
// click to jump, drag edges or body to retime, double-click to add.
// Ctrl+wheel zooms around the cursor, wheel scrolls, toggleZoom() flips
// between the whole track and the last zoom. With hideCuts the cut footage
// drops out and the bar shows the edit as it plays: positions go through
// trackToDisplayMs/displayToTrackMs between track ms and display ms (the same thing when cuts show).
Item {
    id: bar

    required property Timeline timeline
    required property real position
    property int audioTrack: 0  // -1 mixes all tracks
    property CaptionList captions: null
    // Keyframe times by video url string.
    property var keyframes: ({})
    signal seek(real ms)

    property bool hideCuts: true
    // Display ms: track ms, or output ms when cuts are hidden.
    // A trim holds the scale, which would otherwise shift under the pointer as
    // the kept length changes.
    property real heldDuration: 0
    readonly property real duration: heldDuration > 0 ? heldDuration : Math.max(1, hideCuts ? timeline.keptDuration : timeline.duration)
    // Visible window: viewMs display ms from viewStart fill the width.
    property real zoom: 1
    property real viewStart: 0
    property real lastZoom: 8
    readonly property real viewMs: duration / zoom
    readonly property real maxZoom: Math.max(1, duration / 1000)
    readonly property real rulerH: 18
    readonly property real waveH: 72
    readonly property real laneH: captions !== null ? 30 : 0
    readonly property real handleW: 8
    readonly property real captionHandleW: 6
    readonly property var activeHandle: area.grab ?? hover.handle
    property int hovered: -1

    component TrimHandle: Rectangle {
        id: handle
        property bool active: false
        height: parent ? parent.height : 0
        radius: 2
        color: active ? Theme.accentHover : Theme.handleRest

        Row {
            anchors.centerIn: parent
            spacing: 2
            Rectangle {
                width: 1
                height: Math.min(20, Math.round(handle.height * 0.35))
                color: handle.active ? Theme.textBright : Theme.handleGrip
            }
            Rectangle {
                width: 1
                height: Math.min(20, Math.round(handle.height * 0.35))
                color: handle.active ? Theme.textBright : Theme.handleGrip
            }
        }
    }

    // Counts feed the Repeaters, so a drag that rewrites the lists doesn't
    // rebuild every delegate (and reload every frame).
    readonly property var clips: timeline.clips
    readonly property var runs: timeline.runs
    readonly property int clipCount: clips.length
    readonly property int runCount: runs.length
    readonly property bool severalRuns: runCount > 1
    // Dimmed footage: every part of a run outside its clips.
    readonly property var cuts: {
        const out = [];
        for (const r of runs) {
            let from = r.origin;
            // runs and clips update one after the other; skip the stale pair.
            for (let i = r.first; i <= r.last && i < clips.length; i++) {
                if (clips[i].start > from) out.push({ start: from, end: clips[i].start });
                from = clips[i].end;
            }
            if (r.end > from) out.push({ start: from, end: r.end });
        }
        return out;
    }
    readonly property int cutCount: hideCuts ? 0 : cuts.length
    // Display start of each clip when cuts are hidden.
    readonly property var dStarts: {
        const out = [];
        let d = 0;
        for (const c of clips) {
            out.push(d);
            d += c.end - c.start;
        }
        return out;
    }
    // What the filmstrip draws: whole videos, or each clip on its own once
    // the footage between them is hidden. first: a video starts here.
    readonly property var segments: {
        if (!hideCuts)
            return runs.map((r, i) => ({ start: r.origin, end: r.end, origin: r.origin, source: r.source, first: true }));
        return clips.map((c, i) => ({ start: c.start, end: c.end, origin: c.start - c.in, source: c.source,
                                      first: i === 0 || c.source !== clips[i - 1].source || c.in < clips[i - 1].out }));
    }
    readonly property int segmentCount: segments.length
    readonly property real pxPerMs: width / viewMs

    implicitHeight: rulerH + waveH + (laneH > 0 ? laneH + 6 : 0)

    // A time inside hidden footage lands on the edge of the next kept clip.
    function trackToDisplayMs(t) {
        if (!hideCuts) return t;
        for (let i = 0; i < clips.length; i++) {
            if (t < clips[i].start) return dStarts[i];
            if (t <= clips[i].end) return dStarts[i] + t - clips[i].start;
        }
        return timeline.keptDuration;
    }
    // A shared edge belongs to the later clip.
    function displayToTrackMs(d) {
        if (!hideCuts) return d;
        for (let i = 0; i < clips.length; i++) {
            if (d < dStarts[i] + clips[i].end - clips[i].start) return clips[i].start + Math.max(0, d - dStarts[i]);
        }
        return clips.length > 0 ? clips[clips.length - 1].end : 0;
    }
    function xOfDisplay(ms) { return (ms - viewStart) * pxPerMs; }
    function xOf(ms) { return xOfDisplay(trackToDisplayMs(ms)); }
    function msAt(x) { return Math.round(Math.min(Math.max(0, displayToTrackMs(viewStart + x / pxPerMs)), timeline.duration)); }
    // From duration and zoom, not viewMs or maxZoom: change handlers can run
    // before those bindings catch up.
    function clampStart(ms) { return Math.min(Math.max(0, ms), duration - duration / zoom); }
    function source(i) { return timeline.sources[i] ?? { url: "", duration: 0, audioTracks: -1 }; }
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
            zoomTo(lastZoom);
        }
    }
    // Zooms around the playhead; zoom 1 fits the whole edit.
    function zoomTo(z) {
        zoom = Math.min(Math.max(1, z), maxZoom);
        viewStart = clampStart(trackToDisplayMs(position) - viewMs / 2);
    }
    onHideCutsChanged: {
        zoom = Math.min(zoom, Math.max(1, duration / 1000));
        viewStart = clampStart(trackToDisplayMs(position) - duration / zoom / 2);
    }
    onDurationChanged: {
        zoom = Math.min(zoom, Math.max(1, duration / 1000));
        viewStart = clampStart(viewStart);
    }
    // Page along when the playhead leaves the view.
    onPositionChanged: {
        const d = trackToDisplayMs(position);
        if (d < viewStart || d > viewStart + viewMs)
            viewStart = clampStart(d - viewMs * 0.1);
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
    function fileName(u) {
        const s = decodeURIComponent(u.toString());
        return s.slice(s.lastIndexOf("/") + 1);
    }

    // Major tick spacing: the first step leaving ~90 px between labels.
    readonly property real majorMs: {
        const steps = [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600];
        for (const s of steps) {
            if (s * 1000 / viewMs * width >= 90) return s * 1000;
        }
        return 3600000;
    }
    // Source ms per filmstrip frame: frames about 16:9, on a fixed ladder so
    // they stay cached across edits and zooms.
    readonly property real frameStep: {
        const wanted = waveH * 16 / 9 / Math.max(width, 1) * viewMs;
        const steps = [100, 200, 500, 1000, 2000, 5000, 10000, 15000, 30000, 60000, 120000, 300000, 600000];
        for (const s of steps) {
            if (s >= wanted) return s;
        }
        return 1800000;
    }

    // {i, start} for the clip edge under x, or null. At a seam the left half
    // grabs the left clip's end.
    function handleAt(x) {
        for (let i = 0; i < clips.length; i++) {
            const x0 = xOf(clips[i].start), x1 = xOf(clips[i].end);
            if (x >= x0 - 2 && x <= x0 + handleW) return { i: i, start: true };
            if (x >= x1 - handleW && x <= x1 + 2) return { i: i, start: false };
        }
        return null;
    }

    // Track time that fillGap joins or restores at the edge between two
    // clips of one video near x: their seam, or with cuts hidden the start of
    // the footage cut between them. -1 when there is none.
    function seamAt(x) {
        for (let i = 1; i < clips.length; i++) {
            const a = clips[i - 1], b = clips[i];
            if (a.source !== b.source || b.in < a.out) continue;
            const touching = b.start === a.end;
            if (!touching && !hideCuts) continue;
            if (Math.abs(xOf(b.start) - x) <= 6) return touching ? b.start : a.end;
        }
        return -1;
    }

    // Where clip `from` lands when dropped at track time t: its index once
    // moved, and the x of the gap it goes into.
    function dropAt(from, t) {
        const others = clips.filter((_, i) => i !== from);
        let to = 0;
        while (to < others.length && (others[to].start + others[to].end) / 2 < t) to++;
        const x = to < others.length ? xOf(others[to].start) : xOf(others[others.length - 1].end);
        return { to: to, x: x };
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
                x: bar.xOfDisplay(n * bar.majorMs / 10)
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
                objectName: "rulerMajorTick"
                required property int index
                readonly property int n: Math.floor(bar.viewStart / bar.majorMs) + index
                x: bar.xOfDisplay(n * bar.majorMs)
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

    // Filmstrip row.
    Rectangle {
        id: filmRow
        y: bar.rulerH
        width: bar.width
        height: bar.waveH
        z: 1  // above the MouseArea; only the x button takes clicks
        radius: 2
        color: Theme.waveBg
        clip: true

        // Each segment (a whole video, or one clip with cuts hidden): its
        // frames, a shade, caption spans, waveform and keyframe ticks, placed
        // by source time. Track ms u sits at (u - seg.start) * pxPerMs.
        Repeater {
            model: bar.segmentCount
            delegate: Item {
                id: segItem
                required property int index
                // Briefly past the end while the count changes.
                readonly property var seg: bar.segments[index] ?? { start: 0, end: 0, origin: 0, source: 0, first: false }
                readonly property var info: bar.source(seg.source)
                readonly property int thumbKey: Thumbs.key(info.url)
                x: bar.xOf(seg.start)
                width: Math.max(0, (seg.end - seg.start) * bar.pxPerMs)
                height: filmRow.height
                clip: true
                // Only the part on screen paints, however far the zoom.
                readonly property real visX: Math.max(0, -x)
                readonly property real visW: Math.max(0, Math.min(width, bar.width - x) - visX)
                // Source ms at the left of the visible part.
                readonly property real visFrom: seg.start - seg.origin + visX / bar.pxPerMs

                Item {
                    id: film
                    anchors.fill: parent
                    readonly property int first: Math.max(0, Math.floor(segItem.visFrom / bar.frameStep))
                    readonly property int last: Math.min(Math.ceil((segItem.seg.end - segItem.seg.origin) / bar.frameStep),
                                                         Math.ceil((segItem.visFrom + segItem.visW / bar.pxPerMs) / bar.frameStep))
                    readonly property int count: segItem.thumbKey >= 0 ? Math.max(0, last - first) : 0
                    Repeater {
                        model: film.count
                        delegate: Image {
                            required property int index
                            readonly property real time: (film.first + index) * bar.frameStep
                            x: Math.round((segItem.seg.origin + time - segItem.seg.start) * bar.pxPerMs)
                            width: Math.ceil(bar.frameStep * bar.pxPerMs) + 1
                            height: film.height
                            // One decode size for every layout, so frames are cached once.
                            sourceSize.height: 144
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            source: "image://thumbs/" + segItem.thumbKey + "/" + Math.round(time)
                        }
                    }
                }
                // Keeps light footage readable behind the waveform.
                Rectangle {
                    anchors.fill: parent
                    visible: film.count > 0
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#66000000" }
                        GradientStop { position: 0.45; color: "#33000000" }
                        GradientStop { position: 1.0; color: "#B3000000" }
                    }
                }

                // Caption spans, tinted by speaker.
                Repeater {
                    model: bar.captions
                    delegate: Rectangle {
                        id: region
                        required property real start
                        required property real end
                        required property int speaker
                        required property int source
                        readonly property real from: segItem.seg.origin + start
                        readonly property real to: segItem.seg.origin + end
                        readonly property bool on: bar.position >= from && bar.position < to
                        readonly property int tone: speaker > 0 ? speaker : 1
                        readonly property color edge: speaker > 0 ? Theme.speaker(on ? Theme.speakerEdgeOn : Theme.speakerEdge, tone) : "#22FFFFFF"
                        visible: source === segItem.seg.source && to > segItem.seg.start && from < segItem.seg.end
                        x: (from - segItem.seg.start) * bar.pxPerMs
                        width: Math.max(1, (end - start) * bar.pxPerMs)
                        height: filmRow.height
                        color: speaker > 0 ? Theme.speaker(on ? Theme.speakerRegionOn : Theme.speakerRegion, tone)
                                           : on ? "#14FFFFFF" : "#08FFFFFF"
                        Rectangle { width: 1; height: parent.height; color: region.edge }
                        Rectangle { x: parent.width - 1; width: 1; height: parent.height; color: region.edge }
                    }
                }

                Waveform {
                    x: segItem.visX
                    width: segItem.visW
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 2
                    height: film.count > 0 ? Math.round(filmRow.height * 0.55) : filmRow.height - 4
                    source: segItem.info.url
                    track: bar.audioTrack
                    trackCount: segItem.info.audioTracks < 0 ? 1 : segItem.info.audioTracks
                    duration: segItem.visW / bar.pxPerMs
                    viewStart: segItem.visFrom
                    playhead: bar.position - segItem.seg.origin
                    color: film.count > 0 ? Theme.filmWave : Theme.wave
                    playedColor: Theme.played
                }

                // Keyframe ticks along the bottom edge.
                Canvas {
                    x: segItem.visX
                    width: segItem.visW
                    height: parent.height
                    readonly property var keys: bar.keyframes[segItem.info.url.toString()] ?? []
                    readonly property real from: segItem.visFrom
                    readonly property real pxPerMs: bar.pxPerMs
                    visible: keys.length > 0
                    onKeysChanged: requestPaint()
                    onFromChanged: requestPaint()
                    onPxPerMsChanged: requestPaint()
                    onWidthChanged: requestPaint()
                    onPaint: {
                        const g = getContext("2d");
                        g.clearRect(0, 0, width, height);
                        g.fillStyle = "rgba(255, 255, 255, 0.35)";
                        let lastX = -10;
                        for (const ms of keys) {
                            const x = Math.round((ms - from) * pxPerMs);
                            if (x < 0) continue;
                            if (x > width) break;
                            if (x - lastX < 4) continue;
                            lastX = x;
                            g.fillRect(x, height - 5, 1, 5);
                        }
                    }
                }

                // Which video, once there is more than one.
                Rectangle {
                    visible: bar.severalRuns && segItem.seg.first && segItem.width > 60
                    x: 4
                    y: 4
                    width: Math.min(nameLabel.implicitWidth + 10, segItem.width - 8)
                    height: nameLabel.implicitHeight + 4
                    radius: 2
                    color: "#B3141414"
                    clip: true
                    Text {
                        id: nameLabel
                        x: 5
                        anchors.verticalCenter: parent.verticalCenter
                        text: bar.fileName(segItem.info.url) || ("Video " + (segItem.seg.source + 1))
                        color: Theme.textSoft
                        font.family: Theme.mono
                        font.pixelSize: 10
                    }
                }
                // Where one video's footage ends and the next begins, or with
                // cuts hidden, where a cut was taken out.
                Rectangle {
                    visible: segItem.index > 0
                    width: segItem.seg.first ? 2 : 1
                    height: parent.height
                    color: segItem.seg.first ? Theme.timelineBg : Theme.cutShade
                }
            }
        }

        // Cut-out footage, dimmed.
        Repeater {
            model: bar.cutCount
            delegate: Rectangle {
                required property int index
                readonly property var cut: bar.cuts[index] ?? { start: 0, end: 0 }
                x: bar.xOf(cut.start)
                width: Math.max(1, bar.xOf(cut.end) - x)
                height: filmRow.height
                color: Theme.cutShade
            }
        }

        // Clip frames: the trim handles.
        Repeater {
            model: bar.clipCount
            delegate: Item {
                id: clipItem
                required property int index
                readonly property var span: bar.clips[index] ?? { start: 0, end: 0 }
                readonly property bool lifted: area.moving === index
                readonly property bool showHandles: width >= 2 * bar.handleW
                readonly property bool touchesPrev: index > 0 && (bar.hideCuts || span.start === (bar.clips[index - 1]?.end ?? -1))
                x: bar.xOf(span.start)
                width: Math.max(1, bar.xOf(span.end) - x)
                height: filmRow.height
                opacity: lifted ? 0.35 : 1
                readonly property bool whole: bar.clipCount === 1 && span.start === 0 && span.end === bar.timeline.duration

                Rectangle {
                    visible: !clipItem.whole
                    anchors.fill: parent
                    color: "transparent"
                    border.color: Theme.accent
                    border.width: 2
                    radius: 2
                }
                TrimHandle {
                    objectName: "clipStartHandle"
                    visible: clipItem.showHandles
                    x: 0
                    width: bar.handleW
                    active: bar.activeHandle !== null && bar.activeHandle.i === clipItem.index && bar.activeHandle.start
                }
                TrimHandle {
                    objectName: "clipEndHandle"
                    visible: clipItem.showHandles
                    x: clipItem.width - width
                    width: bar.handleW
                    active: bar.activeHandle !== null && bar.activeHandle.i === clipItem.index && !bar.activeHandle.start
                }
                // Separates side-by-side handles at a seam between touching clips.
                Rectangle {
                    visible: clipItem.touchesPrev && clipItem.showHandles
                    x: 0
                    width: 1
                    height: parent.height
                    color: Theme.void_
                }
                Rectangle {
                    visible: bar.hovered === clipItem.index && clipItem.width > 48 && area.moving < 0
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

        // A clip being moved: a ghost under the pointer and the gap it drops into.
        Rectangle {
            visible: area.moving >= 0
            x: area.mouseX - area.grabX
            width: area.moving >= 0 ? (bar.clips[area.moving].end - bar.clips[area.moving].start) * bar.pxPerMs : 0
            height: filmRow.height
            z: 4
            color: Theme.accentRow
            border.color: Theme.accent
            border.width: 2
            radius: 2
        }
        Rectangle {
            visible: area.moving >= 0
            x: area.drop.x - 2
            z: 4
            width: 4
            height: filmRow.height
            radius: 2
            color: Theme.textBright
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
                const here = bar.timeline.locate(at);
                if (here && bar.captions.insertAt(here.ms, bar.source(here.source).duration, here.source) >= 0)
                    bar.seek(at);
            }
        }

        Repeater {
            model: bar.segmentCount
            delegate: Item {
                id: laneRun
                required property int index
                readonly property var seg: bar.segments[index] ?? { start: 0, end: 0, origin: 0, source: 0 }
                x: bar.xOf(seg.start)
                width: Math.max(0, (seg.end - seg.start) * bar.pxPerMs)
                height: lane.height
                clip: true

                Repeater {
                    model: bar.captions
                    delegate: Rectangle {
                        id: block
                        required property int index
                        required property real start
                        required property real end
                        required property string text
                        required property int speaker
                        required property int source

                        readonly property real origin: laneRun.seg.origin
                        readonly property bool on: bar.position >= origin + start && bar.position < origin + end
                        readonly property color ink: speaker > 0 ? Theme.speaker(Theme.speakerInk, speaker) : Theme.textDim
                        readonly property bool showHandles: width >= 16
                        readonly property int activeEdge: drag.pressed
                            ? (drag.mode === 1 || drag.mode === 2 ? drag.mode : 0)
                            : (drag.containsMouse ? drag.edgeAt(drag.mouseX) : 0)
                        visible: source === laneRun.seg.source && origin + end > laneRun.seg.start && origin + start < laneRun.seg.end
                        x: (origin + start - laneRun.seg.start) * bar.pxPerMs
                        width: Math.max(2, (end - start) * bar.pxPerMs - 2)
                        height: lane.height
                        radius: 2
                        opacity: bar.timeline.clipAt(origin + start) >= 0 || bar.timeline.clipAt(origin + end - 1) >= 0 ? 1 : 0.35
                        color: on ? ink : speaker > 0 ? Theme.speaker(Theme.speakerBg, speaker) : Theme.field
                        border.color: on || drag.pressed ? Theme.textBright : "transparent"
                        border.width: 1
                        clip: true

                        TrimHandle {
                            objectName: "captionStartHandle"
                            visible: block.showHandles
                            x: 0
                            width: bar.captionHandleW
                            active: block.activeEdge === 1
                        }
                        TrimHandle {
                            objectName: "captionEndHandle"
                            visible: block.showHandles
                            x: block.width - width
                            width: bar.captionHandleW
                            active: block.activeEdge === 2
                        }
                        Text {
                            anchors.fill: parent
                            anchors.leftMargin: block.showHandles ? bar.captionHandleW + 2 : 6
                            anchors.rightMargin: block.showHandles ? bar.captionHandleW + 2 : 4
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
                                return x <= bar.captionHandleW ? 1 : x >= block.width - bar.captionHandleW ? 2 : 0;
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
                                const limit = bar.source(block.source).duration;
                                let did = false;
                                if (mode === 0) did = bar.captions.shift(block.index, fromStart + dms, limit, first);
                                else if (mode === 1) did = bar.captions.retime(block.index, fromStart + dms, block.end, limit, first);
                                else did = bar.captions.retime(block.index, block.start, fromEnd + dms, limit, first);
                                if (did) first = false;
                                bar.seek(block.origin + (mode === 2 ? block.end - 1 : block.start));
                            }
                            onClicked: mouse => { if (mouse.button === Qt.LeftButton && !moved) bar.seek(block.origin + block.start); }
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
        }
    }

    // Which part of the track is in view.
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
        readonly property real at: bar.trackToDisplayMs(bar.position)
        visible: at >= bar.viewStart && at <= bar.viewStart + bar.viewMs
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
                text: bar.fmt(bar.trackToDisplayMs(bar.position))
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
        readonly property var handle: hovered && inTrack && area.moving < 0 && !area.pressed
            ? bar.handleAt(point.position.x) : null
        cursorShape: area.moving >= 0 ? Qt.ClosedHandCursor
                     : inTrack && bar.handleAt(point.position.x) ? Qt.SizeHorCursor : Qt.ArrowCursor
        onPointChanged: bar.hovered = hovered && inTrack ? bar.timeline.clipAt(bar.msAt(point.position.x)) : -1
        onHoveredChanged: if (!hovered) bar.hovered = -1
    }

    // Ruler and filmstrip row: scrub, trim, split, reorder.
    MouseArea {
        id: area
        width: bar.width
        height: bar.rulerH + bar.waveH
        property var grab: null
        property bool first: false
        // Playhead at press time; the live one follows the dragged edge.
        property real snapMs: 0
        // The grabbed edge at press, in track ms and x: the pointer stands in
        // for it, measured from there, since with cuts hidden the footage
        // around it re-lays out as it moves.
        property real edgeMs: 0
        property real edgeX: 0
        // Clip under the press, which a hold lifts to move.
        property int pressClip: -1
        property real pressX: 0
        property int moving: -1
        property real grabX: 0
        readonly property var drop: moving >= 0 ? bar.dropAt(moving, bar.msAt(mouseX)) : ({ to: 0, x: 0 })

        function dragTo(x) {
            if (!grab) {
                bar.seek(bar.msAt(x));
                return;
            }
            const t = Math.round(edgeMs + (x - edgeX) / bar.pxPerMs);
            const snapped = Math.abs(t - snapMs) * bar.pxPerMs <= 8 ? Math.round(snapMs) : t;
            if (bar.timeline.trim(grab.i, grab.start, snapped, first))
                first = false;
            const c = bar.timeline.clips[grab.i];
            if (c) bar.seek(grab.start ? c.start : c.end - 1);
        }

        Timer {
            id: hold
            interval: 350
            onTriggered: {
                if (area.pressClip < 0 || bar.clipCount < 2) return;
                area.moving = area.pressClip;
                area.grabX = area.pressX - bar.xOf(bar.clips[area.moving].start);
            }
        }

        onPressed: mouse => {
            grab = mouse.y >= bar.rulerH ? bar.handleAt(mouse.x) : null;
            first = true;
            snapMs = bar.position;
            pressX = mouse.x;
            if (grab) {
                edgeMs = grab.start ? bar.clips[grab.i].start : bar.clips[grab.i].end;
                edgeX = bar.xOf(edgeMs);
                bar.heldDuration = bar.duration;
            }
            pressClip = !grab && mouse.y >= bar.rulerH ? bar.timeline.clipAt(bar.msAt(mouse.x)) : -1;
            if (pressClip >= 0) hold.restart();
            if (!grab) dragTo(mouse.x);
        }
        onPositionChanged: mouse => {
            if (moving >= 0) return;
            // Dragging before the hold fires scrubs instead.
            if (Math.abs(mouse.x - pressX) > 4) hold.stop();
            dragTo(mouse.x);
        }
        onReleased: {
            hold.stop();
            if (moving >= 0) {
                const from = moving, to = drop.to;
                moving = -1;
                if (bar.timeline.move(from, to)) bar.seek(bar.timeline.clips[to].start);
            }
            grab = null;
            bar.heldDuration = 0;
            pressClip = -1;
        }
        onCanceled: {
            hold.stop();
            moving = -1;
            grab = null;
            bar.heldDuration = 0;
            pressClip = -1;
        }
        onDoubleClicked: mouse => {
            hold.stop();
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
