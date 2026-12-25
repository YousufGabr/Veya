import QtQuick
import ".."
import "../components"

// Title and explanation on the left, the control on the right, or below when there is little room.
Item {
    id: row
    property string title
    property string detail
    default property alias control: holder.data
    readonly property bool stacked: width < holder.childrenRect.width + 240
    width: parent ? parent.width : 500
    implicitHeight: (stacked ? texts.implicitHeight + 8 + holder.height : Math.max(texts.implicitHeight, holder.height)) + 24
    Column {
        id: texts
        y: row.stacked ? 12 : Math.round((row.height - height) / 2)
        width: row.stacked ? row.width : row.width - holder.width - 24
        spacing: 3
        WLabel { width: parent.width; text: row.title }
        WLabel { width: parent.width; visible: text; subtle: true; text: row.detail }
    }
    Item {
        id: holder
        width: childrenRect.width; height: childrenRect.height
        x: row.stacked ? 0 : row.width - width
        y: row.stacked ? texts.y + texts.height + 8 : Math.round((row.height - height) / 2)
    }
    Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.line }
}
