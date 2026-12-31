import QtQuick
import QtQuick.Templates as T
import ".."

T.Switch {
    id: s
    property string name: text
    implicitWidth: 44; implicitHeight: 28
    focusPolicy: Qt.TabFocus
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checkable: true
    Accessible.checked: checked
    indicator: Rectangle {
        y: 2; width: 44; height: 24; radius: 12
        color: Theme.surface
        border { width: 1; color: Theme.fieldLine }
        Rectangle {
            anchors.fill: parent
            radius: 12
            gradient: FlowGradient {}
            opacity: s.checked ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        }
        Rectangle {
            readonly property real size: s.checked ? 18 : 14
            x: s.checked ? 44 - 3 - width : 5
            y: (24 - height) / 2
            width: size + (s.down ? 5 : 0); height: size; radius: height / 2      // stretches while it is held
            color: s.checked ? Theme.flowText : Theme.subtle
            Behavior on x { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
            Behavior on width { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
            Behavior on height { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: Theme.normal } }
        }
        FocusRing { visible: s.visualFocus }
    }
}
