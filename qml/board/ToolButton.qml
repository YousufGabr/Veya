import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Once a tablet was seen, small marks tell whether mouse or pen has this tool.
WIconButton {
    id: b
    property var tools: []
    readonly property bool mouseOn: tools.includes(Board.mouseTool)
    readonly property bool penOn: Board.tabletSeen && tools.includes(Board.penTool)
    active: mouseOn || penOn
    DeviceMarks { mouse: b.mouseOn; pen: b.penOn; anchors { right: parent.right; top: parent.top; margins: 1 } }
}
