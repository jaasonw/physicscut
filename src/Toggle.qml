import QtQuick
import QtQuick.Controls.Basic

// Label on the left, pill switch on the right ("Tell speakers apart").
Switch {
    id: sw

    focusPolicy: Qt.NoFocus
    font.family: Theme.sans
    font.pixelSize: 13
    padding: 0
    indicator: Rectangle {
        x: sw.width - width
        y: (sw.height - height) / 2
        implicitWidth: 36
        implicitHeight: 20
        radius: 10
        color: sw.checked ? Theme.accent : Theme.stripeA
        border.color: sw.checked ? Theme.accent : "#6A6A6A"
        opacity: sw.enabled ? 1 : 0.5
        Behavior on color { ColorAnimation { duration: 150 } }
        Rectangle {
            x: sw.checked ? 19 : 3
            y: 3
            width: 14
            height: 14
            radius: 7
            color: Theme.textBright
            Behavior on x { NumberAnimation { duration: 150 } }
        }
    }
    contentItem: Text {
        rightPadding: sw.indicator.width + 8
        text: sw.text
        font: sw.font
        color: Theme.textSoft
        verticalAlignment: Text.AlignVCenter
    }
}
