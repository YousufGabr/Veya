import QtQuick
import QtQuick.Controls.Basic
import Whiteboard.Canvas
import Whiteboard.Fake

ApplicationWindow {
    width: 1200; height: 800; visible: true
    title: "Whiteboard (stand-in interface)"
    WhiteboardCanvas { id: canvas; objectName: "canvas"; anchors.fill: parent }
    Button {
        property bool blocksCanvas: true
        objectName: "undo"
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; margins: 16 }
        text: "Undo"; enabled: Board.canUndo; onClicked: Board.undo()
    }
    Component.onCompleted: Board.open(canvas)
    onClosing: Board.close()
}
