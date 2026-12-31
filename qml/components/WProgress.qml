import QtQuick
import ".."

// How far something is, from 0 to 1.
Rectangle {
    id: root
    property real value: 0
    property bool warning
    implicitWidth: 180; implicitHeight: 6
    radius: height / 2
    color: Theme.line
    Rectangle {
        width: Math.max(root.value > 0 ? height : 0, Math.min(1, root.value) * parent.width)
        height: parent.height; radius: height / 2
        color: Theme.danger
        gradient: root.warning ? null : flow
        FlowGradient { id: flow }
        Behavior on width { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }
}
