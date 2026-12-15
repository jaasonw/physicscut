pragma Singleton
import QtQuick

// Tokens from the "physicscut Redesign" Claude Design file.
QtObject {
    // Surfaces, darkest to lightest.
    readonly property color void_: "#141414"
    readonly property color divider: "#161616"
    readonly property color stripeA: "#1B1B1B"
    readonly property color stripeB: "#1F1F1F"
    readonly property color timelineBg: "#1E1E1E"
    readonly property color canvas: "#232323"
    readonly property color panel: "#2A2A2A"
    readonly property color field: "#3A3A3A"
    readonly property color fieldHover: "#454545"
    readonly property color hoverWash: "#0DFFFFFF"   // rgba(255,255,255,0.05)
    readonly property color rowHover: "#0AFFFFFF"    // rgba(255,255,255,0.04)
    readonly property color outline: "#29FFFFFF"     // rgba(255,255,255,0.16)
    readonly property color separator: "#14FFFFFF"   // rgba(255,255,255,0.08)

    // Text.
    readonly property color text: "#D8D8D8"
    readonly property color textBright: "#FFFFFF"
    readonly property color textSoft: "#C4C4C4"
    readonly property color textBody: "#B0B0B0"
    readonly property color textDim: "#A6A6A6"
    readonly property color muted: "#8C8C8C"
    readonly property color faint: "#7C7C7C"
    readonly property color ghost: "#5A5A5A"
    readonly property color frameLabel: "#4A4D54"

    // Accent.
    readonly property color accent: "#2C7BE5"
    readonly property color accentHover: "#4A90F0"
    readonly property color accentRow: "#3D2C7BE5"   // rgba(44,123,229,0.24)
    readonly property color played: "#9FC4F5"

    // Timeline.
    readonly property color waveBg: "#2A2A2A"
    readonly property color wave: "#5C5C5C"
    readonly property color filmWave: "#D9FFFFFF"     // over the filmstrip
    readonly property color waveMid: "#333333"
    readonly property color tickMajor: "#5A5A5A"
    readonly property color tickMinor: "#4A4A4A"
    readonly property color cutShade: "#B3141414"
    readonly property color handleRest: "#732C7BE5"   // rgba(44,123,229,0.45)
    readonly property color handleGrip: "#99FFFFFF"   // rgba(255,255,255,0.60)

    readonly property color errorText: "#FF8A80"
    readonly property color errorBg: "#2A1215"
    readonly property color okText: "#9BD49B"
    readonly property color okBg: "#1C2A1E"
    readonly property color closeHover: "#C42B1C"

    // Per speaker, from oklch(0.74 0.12 h): full colour, the dark chip wash
    // (22% over #1b1b1b), and the waveform region tint (7% / 16% when playing).
    readonly property var speakerInk: ["#65B2F1", "#6FC082", "#D79F4C", "#ED8B8B"]
    readonly property var speakerBg: ["#2B3C4A", "#2D3F32", "#443826", "#493434"]
    readonly property var speakerRegion: ["#1265B2F1", "#126FC082", "#12D79F4C", "#12ED8B8B"]
    readonly property var speakerRegionOn: ["#2965B2F1", "#296FC082", "#29D79F4C", "#29ED8B8B"]
    readonly property var speakerEdge: ["#4C65B2F1", "#4C6FC082", "#4CD79F4C", "#4CED8B8B"]
    readonly property var speakerEdgeOn: ["#B265B2F1", "#B26FC082", "#B2D79F4C", "#B2ED8B8B"]
    function speaker(colors, id) { return colors[(id - 1) % colors.length]; }

    // Bundled so the app looks the same on every machine (SIL OFL).
    readonly property FontLoader geist: FontLoader { source: "../assets/fonts/Geist.ttf" }
    readonly property FontLoader geistMono: FontLoader { source: "../assets/fonts/GeistMono.ttf" }
    readonly property string sans: geist.status === FontLoader.Ready ? geist.name : "Segoe UI"
    readonly property string mono: geistMono.status === FontLoader.Ready ? geistMono.name : "Cascadia Mono"

    readonly property int radius: 3
    readonly property int gap: 16
}
