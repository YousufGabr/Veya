import QtQuick
import QtQuick.Templates as T
import ".."

T.AbstractButton {
    id: b
    property string iconName
    property string detail
    property bool danger
    width: parent ? parent.width : implicitWidth
    implicitWidth: row.implicitWidth + 28 + (detail ? side.implicitWidth + 24 : 0)
    implicitHeight: Theme.field
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    font.pixelSize: Theme.fontSize
    Accessible.role: Accessible.MenuItem
    Accessible.name: text
    contentItem: Item {
        Row {
            id: row
            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 10
            Icon { visible: b.iconName; name: b.iconName; size: 18; color: b.danger ? Theme.danger : Theme.text; anchors.verticalCenter: parent.verticalCenter }
            Text { text: b.text; font: b.font; color: !b.enabled ? Theme.disabled : b.danger ? Theme.danger : Theme.text; anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText }
        }
        Text { id: side; text: b.detail; font.pixelSize: Theme.smallFont; color: Theme.subtle; anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } }
    }
    background: Rectangle {
        radius: 6
        color: b.down ? Theme.pressed : b.hovered ? Theme.hover : "transparent"
        FocusRing { visible: b.visualFocus }
    }
}
