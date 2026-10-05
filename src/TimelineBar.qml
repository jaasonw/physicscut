pragma ComponentBehavior: Bound
import QtQuick
import Pbsub

// Clips as blocks over the source duration. Drag empty space to scrub, drag a
// clip's edge handle to trim, double-click to split or restore, hover for x.
Item {
    id: bar

    required property Timeline timeline
    required property real position
    signal seek(real ms)

    readonly property real duration: Math.max(1, timeline.duration)
    readonly property real handleW: 8
    property int hovered: -1

    implicitHeight: 64

    function xOf(ms) { return ms / duration * width; }
    function msAt(x) { return Math.round(Math.min(Math.max(0, x / width * duration), timeline.duration)); }

    // {i, start} for the handle under x, or null. Handles sit inside the clip,
    // so at a seam the left half grabs the left clip's end.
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

    Rectangle {
        id: track
        anchors.fill: parent
        z: 1  // above the MouseArea; only the x button takes clicks
        radius: Theme.radius
        color: Theme.border

        Repeater {
            model: bar.timeline.clips
            delegate: Rectangle {
                id: clip
                required property var modelData
                required property int index
                x: bar.xOf(modelData.start)
                width: Math.max(1, bar.xOf(modelData.end) - x)
                height: track.height
                radius: Theme.radius
                color: Theme.accentBg
                border.color: Theme.accent
                border.width: 1

                Rectangle {
                    width: bar.handleW
                    height: parent.height
                    radius: Theme.radius
                    color: Theme.accent
                }
                Rectangle {
                    x: parent.width - width
                    width: bar.handleW
                    height: parent.height
                    radius: Theme.radius
                    color: Theme.accent
                }
                Rectangle {
                    visible: bar.hovered === clip.index && clip.width > 48
                    x: parent.width - width - bar.handleW - 4
                    y: 4
                    z: 2
                    width: 18
                    height: 18
                    radius: 4
                    color: removeArea.containsMouse ? Theme.ink : Theme.surface
                    border.color: Theme.border
                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        font.pixelSize: 14
                        color: removeArea.containsMouse ? "#FFFFFF" : Theme.text
                    }
                    MouseArea {
                        id: removeArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: bar.timeline.remove(clip.index)
                    }
                }
            }
        }

        Rectangle {
            x: bar.xOf(bar.position) - width / 2
            z: 3
            width: 2
            height: track.height + 8
            y: -4
            color: Theme.ink
        }
    }

    HoverHandler {
        id: hover
        cursorShape: bar.handleAt(point.position.x) ? Qt.SizeHorCursor : Qt.ArrowCursor
        onPointChanged: bar.hovered = hovered ? bar.timeline.clipAt(bar.msAt(point.position.x)) : -1
        onHoveredChanged: if (!hovered) bar.hovered = -1
    }

    MouseArea {
        anchors.fill: parent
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
            grab = bar.handleAt(mouse.x);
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
