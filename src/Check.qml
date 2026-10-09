import QtQuick
import QtQuick.Controls.Basic

CheckBox {
    id: box

    focusPolicy: Qt.NoFocus
    font.family: Theme.sans
    font.pixelSize: 13
    padding: 0
    spacing: 8
    indicator: Rectangle {
        y: (box.height - height) / 2
        implicitWidth: 16
        implicitHeight: 16
        radius: Theme.radius
        color: box.checked ? Theme.accent : "transparent"
        border.color: box.checked ? Theme.accent : Theme.outline
        opacity: box.enabled ? 1 : 0.4
        Text {
            anchors.centerIn: parent
            visible: box.checked
            text: "✓"
            color: Theme.textBright
            font.pixelSize: 11
        }
    }
    contentItem: Text {
        leftPadding: box.indicator.width + box.spacing
        text: box.text
        font: box.font
        color: box.enabled ? Theme.textSoft : Theme.faint
        verticalAlignment: Text.AlignVCenter
    }
}
