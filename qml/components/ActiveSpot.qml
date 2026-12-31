import QtQuick
import ".."

// The ground of a tool: grows in when the tool is chosen, lights up under the pointer.
Item {
    id: root
    property bool active
    property bool hovered
    property bool down
    property bool focused
    property real radius: Math.min(width, height) / 2
    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: root.down ? Theme.pressed : Theme.hover
        opacity: !root.active && (root.hovered || root.down) ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
    }
    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: Theme.accentSoft
        border { width: 1; color: Theme.accent }
        opacity: root.active ? 1 : 0
        scale: root.active ? 1 : 0.7
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        Behavior on scale { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutBack } }
    }
    FocusRing { visible: root.focused }
}
