import QtQuick
import QtQuick.Controls.Basic

Button {
    id: b

    property bool primary: false

    focusPolicy: Qt.NoFocus
    padding: 8
    horizontalPadding: 14
    font.pixelSize: 13
    scale: b.down ? 0.98 : 1
    contentItem: Text {
        text: b.text
        font: b.font
        color: b.primary ? "#FFFFFF" : Theme.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        opacity: b.enabled ? 1 : 0.4
    }
    background: Rectangle {
        radius: Theme.radius
        color: b.primary ? (b.hovered ? Theme.inkHover : Theme.ink) : (b.hovered ? Theme.canvas : Theme.surface)
        border.width: b.primary ? 0 : 1
        border.color: Theme.border
        opacity: b.enabled ? 1 : 0.6
    }
}
