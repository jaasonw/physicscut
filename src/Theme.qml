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

    readonly property string sans: "Segoe UI Variable Text"
    readonly property string mono: "Cascadia Mono"
    readonly property int radius: 6
    readonly property int gap: 12
}
