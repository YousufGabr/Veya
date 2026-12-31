import QtQuick
import QtQuick.Templates as T
import ".."

// "settled" comes once after dragging or a key press, so that a drag is one change only.
T.Slider {
    id: s
    property string name
    signal settled(real value)
    implicitWidth: 200; implicitHeight: 28
    padding: 4
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    Accessible.role: Accessible.Slider
    Accessible.name: name
    onPressedChanged: if (!pressed) settled(value)
    onMoved: if (!pressed) settled(value)
    background: Rectangle {
        x: s.leftPadding + 8; y: Math.round(s.height / 2) - 3
        width: s.availableWidth - 16; height: 6; radius: 3
        color: Theme.line
        Rectangle { width: s.visualPosition * parent.width; height: 6; radius: 3; gradient: FlowGradient {} }
    }
    handle: Rectangle {
        x: s.leftPadding + s.visualPosition * (s.availableWidth - width)
        y: Math.round((s.height - height) / 2)
        width: 18; height: 18; radius: 9
        scale: s.pressed ? 1.25 : s.hovered ? 1.12 : 1
        color: Theme.surface
        border { width: 5; color: Theme.teal }
        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
        FocusRing { visible: s.visualFocus }
    }
}
