import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

T.AbstractButton {
    id: b
    required property int index
    required property string name
    required property int texture
    required property color penColor
    readonly property bool current: Board.penIndex === index
    readonly property bool mouseOn: current && Board.mouseTool === "draw"
    readonly property bool penOn: current && Board.tabletSeen && Board.penTool === "draw"
    readonly property bool active: mouseOn || penOn
    signal menu()
    implicitWidth: 34; implicitHeight: 56
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    clip: true
    Accessible.role: Accessible.RadioButton
    Accessible.name: qsTr("Pen %1: %2").arg(index + 1).arg(name)
    Accessible.checkable: true
    Accessible.checked: active
    onClicked: if (active && Board.clickTool() === "draw") menu(); else Board.usePen(index)
    onPressAndHold: menu()
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: b.menu() }
    background: Item {
        Rectangle {
            anchors { fill: parent; topMargin: 8; bottomMargin: 8; leftMargin: 1; rightMargin: 1 }
            radius: Theme.smallRadius
            color: b.active ? Theme.accentSoft : b.hovered ? Theme.hover : "transparent"
            FocusRing { visible: b.visualFocus; anchors.margins: 0 }
        }
        PenIcon {
            x: 3
            y: b.active ? 7 : b.current ? 13 : 18
            texture: b.texture
            penColor: b.penColor
            Behavior on y { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
        }
        Rectangle {      // hides the lower end of the pen, so that it seems to stand in the bar
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 1 }
            height: 3
            color: b.active ? Theme.accent : Theme.surface
        }
    }
    DeviceMarks { mouse: b.mouseOn; pen: b.penOn; anchors { right: parent.right; top: parent.top; topMargin: 1 } }
    WTip { visible: b.hovered && !b.down; text: b.active ? qsTr("%1 — press again to change it").arg(b.name) : b.name }
}
