pragma Singleton
import QtQuick

QtObject {
    readonly property color canvas: "#F7F6F3"
    readonly property color surface: "#FFFFFF"
    readonly property color border: "#EAEAEA"
    readonly property color text: "#2F3437"
    readonly property color muted: "#787774"
    readonly property color ink: "#111111"
    readonly property color inkHover: "#333333"
    readonly property color stage: "#161616"
    readonly property color accent: "#1F6C9F"
    readonly property color accentBg: "#E1F3FE"
    readonly property color errorText: "#9F2F2D"
    readonly property color errorBg: "#FDEBEC"

    // Per speaker: ink on light, wash behind chips, ink on the dark video.
    readonly property var speakerInk: ["#1F6C9F", "#346538", "#956400", "#9F2F2D"]
    readonly property var speakerBg: ["#E1F3FE", "#EDF3EC", "#FBF3DB", "#FDEBEC"]
    readonly property var speakerOnDark: ["#8CCBF7", "#9BD49B", "#F2C46D", "#F59A93"]
    function speaker(colors, id) { return colors[(id - 1) % colors.length]; }

    readonly property string sans: "Segoe UI Variable Text"
    readonly property string mono: "Cascadia Mono"
    readonly property int radius: 6
    readonly property int gap: 12
}
