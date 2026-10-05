import QtQuick
import QtQuick.Controls.Basic

ComboBox {
    id: box

    focusPolicy: Qt.NoFocus
    font.pixelSize: 13
    contentItem: Text {
        leftPadding: 12
        rightPadding: 28
        text: box.displayText
        font: box.font
        color: Theme.text
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    indicator: Text {
        x: box.width - width - 12
        anchors.verticalCenter: parent.verticalCenter
        text: "▾"
        color: Theme.muted
    }
    background: Rectangle {
        implicitHeight: 34
        implicitWidth: 140
        radius: Theme.radius
        color: box.hovered ? Theme.canvas : Theme.surface
        border.color: Theme.border
    }
}
