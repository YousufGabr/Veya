import QtQuick
import QtQuick.Templates as T
import ".."

// A square button with an icon only. "hint" is its name for screen readers too.
T.Button {
    id: b
    property string iconName
    property color iconColor: Theme.text
    property string hint
    property string shortcut
    property bool active
    implicitWidth: Theme.cell; implicitHeight: Theme.cell
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: hint
    Accessible.checkable: active
    Accessible.checked: active
    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: b.iconName
            color: !b.enabled ? Theme.disabled : b.active ? Theme.accent : b.iconColor
        }
    }
    background: Rectangle {
        radius: Theme.smallRadius
        color: b.active ? Theme.accentSoft : b.down ? Theme.pressed : b.hovered ? Theme.hover : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        FocusRing { visible: b.visualFocus }
    }
    WTip { visible: b.hint && b.hovered && !b.down; text: b.shortcut ? b.hint + "  (" + b.shortcut + ")" : b.hint }
}
