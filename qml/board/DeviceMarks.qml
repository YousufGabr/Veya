import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

Row {
    property bool mouse
    property bool pen
    visible: Board.tabletSeen && (mouse || pen)
    spacing: 1
    Repeater {
        model: [parent.mouse ? "mouse" : "", parent.pen ? "stylus" : ""]
        Rectangle {
            required property string modelData
            visible: modelData
            width: 14; height: 14; radius: 7
            color: Theme.accent
            Icon { anchors.centerIn: parent; name: parent.modelData; size: 10; color: Theme.accentText }
        }
    }
}
