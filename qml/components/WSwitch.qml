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
        color: s.checked ? Theme.accent : Theme.surface
        border { width: s.checked ? 0 : 1; color: Theme.fieldLine }
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        Rectangle {
            x: s.checked ? 23 : 4; y: s.checked ? 3 : 4
            width: s.checked ? 18 : 16; height: width; radius: 9
            color: s.checked ? Theme.accentText : Theme.subtle
            Behavior on x { NumberAnimation { duration: Theme.fast } }
        }
        FocusRing { visible: s.visualFocus; radius: 14 }
    }
}
