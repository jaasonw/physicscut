import QtQuick
import QtQuick.Layouts

// The window's own title bar (the window is frameless): logo, file name,
// edit and file actions, and the minimize / maximize / close buttons. Drag
// to move (Windows snapping still applies), double-click to maximize.
Rectangle {
    id: bar

    required property var window
    property string fileName: ""
    property bool canUndo: false
    property bool canRedo: false
    property bool canExport: false
    signal undo()
    signal redo()
    signal toggleHelp()
    signal openFile()
    signal addFile()
    property bool canAdd: false
    signal exportFile()

    implicitHeight: 44
    color: Theme.canvas

    function toggleMaximized() {
        if (window.visibility === 4) window.showNormal();  // Window.Maximized
        else window.showMaximized();
    }

    MouseArea {
        anchors.fill: parent
        onPressed: bar.window.startSystemMove()
        onDoubleClicked: bar.toggleMaximized()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        spacing: 12

        RowLayout {
            spacing: 10
            Layout.fillWidth: true
            Rectangle {
                implicitWidth: 18
                implicitHeight: 18
                radius: 2
                color: Theme.accent
                Canvas {
                    anchors.fill: parent
                    onPaint: {
                        const g = getContext("2d");
                        g.fillStyle = "#FFFFFF";
                        g.beginPath();
                        g.moveTo(8, 5);
                        g.lineTo(14, 9);
                        g.lineTo(8, 13);
                        g.closePath();
                        g.fill();
                    }
                }
            }
            Text {
                text: "physicscut"
                color: Theme.text
                font.family: Theme.sans
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
            Text {
                visible: bar.fileName !== ""
                text: "/"
                color: Theme.ghost
                font.family: Theme.sans
                font.pixelSize: 13
            }
            Text {
                text: bar.fileName
                color: Theme.textDim
                font.family: Theme.sans
                font.pixelSize: 13
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
        }

        RowLayout {
            spacing: 6
            Btn { kind: "ghost"; text: "Undo"; enabled: bar.canUndo; onClicked: bar.undo() }
            Btn { kind: "ghost"; text: "Redo"; enabled: bar.canRedo; onClicked: bar.redo() }
            Btn { kind: "ghost"; mono: true; text: "?"; onClicked: bar.toggleHelp() }
            Rectangle {
                implicitWidth: 1
                implicitHeight: 18
                color: Theme.separator
                Layout.leftMargin: 6
                Layout.rightMargin: 6
            }
            Btn { text: "Add video"; visible: bar.canAdd; onClicked: bar.addFile() }
            Btn { text: "Open"; onClicked: bar.openFile() }
            Btn { primary: true; text: "Export"; enabled: bar.canExport; onClicked: bar.exportFile() }
        }

        Row {
            Layout.fillHeight: true
            Layout.leftMargin: 8

            component WindowButton: Rectangle {
                id: wb
                property color hoverColor: Theme.divider
                signal clicked()
                width: 46
                height: parent.height
                color: hover.containsMouse ? hoverColor : "transparent"
                MouseArea {
                    id: hover
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: wb.clicked()
                }
            }

            WindowButton {
                onClicked: bar.window.showMinimized()
                Rectangle { anchors.centerIn: parent; width: 10; height: 1; color: Theme.textDim }
            }
            WindowButton {
                onClicked: bar.toggleMaximized()
                Rectangle {
                    anchors.centerIn: parent
                    width: 9
                    height: 9
                    radius: 1
                    color: "transparent"
                    border.color: Theme.textDim
                }
            }
            WindowButton {
                hoverColor: Theme.closeHover
                onClicked: bar.window.close()
                Rectangle { anchors.centerIn: parent; width: 12; height: 1; rotation: 45; color: Theme.textSoft }
                Rectangle { anchors.centerIn: parent; width: 12; height: 1; rotation: -45; color: Theme.textSoft }
            }
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.divider
    }
}
