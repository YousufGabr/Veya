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
            id: ring
            property real inset: b.chosen ? 0 : b.hovered ? 1 : 3
            Behavior on inset { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
            anchors { fill: parent; margins: inset }
            radius: width / 2
            color: "transparent"
            border { width: b.chosen ? 2 : 0; color: Theme.accent }
            Rectangle {
                anchors { fill: parent; margins: b.chosen ? 4 : 0 }
                radius: width / 2
                color: b.color
                border { width: 1; color: Theme.edge }
            }
        }
        FocusRing { visible: b.visualFocus; radius: width / 2 }
    }
    WTip { visible: b.hovered && !b.down; text: b.name }
}
