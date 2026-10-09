import QtQuick
import QtQuick.Controls.Basic

// Buttons from the design: primary (blue), outline, ghost (no fill) and
// field (grey fill, like the selects).
Button {
    id: b

    property string kind: "outline"
    property bool primary: false  // shorthand for kind: "primary"
    property bool mono: false
    readonly property string look: primary ? "primary" : kind

    focusPolicy: Qt.NoFocus
    implicitHeight: 28
    padding: 0
    horizontalPadding: look === "primary" ? 14 : look === "ghost" ? 10 : 12
    font.family: mono ? Theme.mono : Theme.sans
    font.pixelSize: mono ? 11 : 13
    font.weight: look === "primary" ? Font.Medium : Font.Normal
    contentItem: Text {
        text: b.text
        font: b.font
        color: b.look === "primary" ? Theme.textBright
               : b.look === "ghost" ? (b.hovered ? Theme.text : Theme.muted)
               : b.look === "field" ? (b.hovered ? Theme.text : Theme.textDim)
               : Theme.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        opacity: b.enabled ? 1 : 0.4
    }
    background: Rectangle {
        radius: Theme.radius
        color: b.look === "primary" ? (b.hovered ? Theme.accentHover : Theme.accent)
               : b.look === "field" ? (b.hovered ? Theme.fieldHover : Theme.field)
               : b.hovered ? Theme.hoverWash : "transparent"
        border.width: b.look === "outline" ? 1 : 0
        border.color: Theme.outline
        opacity: b.enabled ? 1 : 0.5
    }
}
