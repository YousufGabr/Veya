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
    Accessible.role: Accessible.Slider
    Accessible.name: name
    onPressedChanged: if (!pressed) settled(value)
    onMoved: if (!pressed) settled(value)
    background: Rectangle {
        x: s.leftPadding + 8; y: Math.round(s.height / 2) - 2
        width: s.availableWidth - 16; height: 4; radius: 2
        color: Theme.line
        Rectangle { width: s.visualPosition * parent.width; height: 4; radius: 2; color: Theme.accent }
    }
    handle: Rectangle {
        x: s.leftPadding + s.visualPosition * (s.availableWidth - width)
        y: Math.round((s.height - height) / 2)
        width: 18; height: 18; radius: 9
        color: Theme.surface
        border { width: s.pressed ? 6 : 5; color: Theme.accent }
        FocusRing { visible: s.visualFocus; radius: 12 }
    }
}
