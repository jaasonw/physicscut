pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// Grey field dropdown with a chevron, as in the design's model picker.
ComboBox {
    id: box

    property bool mono: true

    focusPolicy: Qt.NoFocus
    implicitHeight: 32
    font.family: mono ? Theme.mono : Theme.sans
    font.pixelSize: mono ? 11.5 : 12
    ToolTip.visible: hovered && !popup.visible && currentLabel.truncated
    ToolTip.delay: 300
    ToolTip.text: displayText
    contentItem: Text {
        id: currentLabel
        leftPadding: 10
        rightPadding: 24
        text: box.displayText
        font: box.font
        color: Theme.textSoft
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    indicator: Item {
        x: box.width - 22
        width: 12
        height: box.height
        // A rotated corner, like the design's CSS chevron.
        Rectangle {
            width: 6
            height: 6
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -2
            rotation: 45
            color: "transparent"
            border.width: 0
            Rectangle { x: 4.5; width: 1.5; height: 6; color: Theme.muted }
            Rectangle { y: 4.5; width: 6; height: 1.5; color: Theme.muted }
        }
    }
    background: Rectangle {
        radius: Theme.radius
        color: box.hovered ? Theme.fieldHover : Theme.field
        opacity: box.enabled ? 1 : 0.5
    }
    popup: Popup {
        y: box.height + 4
        width: box.width
        padding: 4
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 320)
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: box.popup.visible ? box.delegateModel : null
            currentIndex: box.highlightedIndex
        }
        background: Rectangle {
            radius: Theme.radius
            color: Theme.field
            border.color: Theme.divider
        }
    }
    delegate: ItemDelegate {
        id: item
        required property int index
        required property var modelData
        width: box.width - 8
        height: 28
        highlighted: box.highlightedIndex === index
        ToolTip.visible: hovered && itemLabel.truncated
        ToolTip.delay: 250
        ToolTip.text: itemLabel.text
        contentItem: Text {
            id: itemLabel
            text: box.textRole ? item.modelData[box.textRole] : item.modelData
            font: box.font
            color: item.highlighted ? Theme.textBright : Theme.textSoft
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 2
            color: item.highlighted ? Theme.accent : "transparent"
        }
    }
}
