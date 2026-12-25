import QtQuick
import QtQuick.Templates as T
import ".."

T.AbstractButton {
    id: b
    property color color
    property bool chosen
    property string name: String(color).toUpperCase()
    implicitWidth: 28; implicitHeight: 28
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    Accessible.role: Accessible.RadioButton
    Accessible.name: name
    Accessible.checkable: true
    Accessible.checked: chosen
    background: Item {
        Rectangle {
            anchors { fill: parent; margins: b.chosen ? 0 : b.hovered ? 1 : 3 }
            radius: width / 2
            color: "transparent"
            border { width: b.chosen ? 2 : 0; color: Theme.accent }
            Rectangle {
                anchors { fill: parent; margins: b.chosen ? 4 : 0 }
                radius: width / 2
                color: b.color
                border { width: 1; color: "#40000000" }
            }
        }
        FocusRing { visible: b.visualFocus; radius: width / 2 }
    }
    WTip { visible: b.hovered && !b.down; text: b.name }
}
