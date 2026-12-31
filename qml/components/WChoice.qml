import QtQuick
import QtQuick.Templates as T
import ".."

T.AbstractButton {
    id: b
    property string iconName
    property string hint
    property bool inRow                   // the row marks the chosen one itself
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    font.pixelSize: Theme.fontSize
    Accessible.role: Accessible.RadioButton
    Accessible.name: text || hint
    Accessible.checkable: true
    Accessible.checked: checked
    contentItem: Item {
        Row {
            anchors.centerIn: parent
            spacing: 6
            scale: b.down ? 0.95 : 1
            Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
            Icon { visible: b.iconName; name: b.iconName; size: 18; color: b.checked ? Theme.accent : Theme.text; anchors.verticalCenter: parent.verticalCenter }
            Text {
                visible: b.text
                text: b.text; font: b.font; color: b.checked ? Theme.accent : Theme.text
                anchors.verticalCenter: parent.verticalCenter
                Behavior on color { ColorAnimation { duration: Theme.fast } }
            }
        }
    }
    background: Rectangle {
        radius: b.inRow ? height / 2 : Theme.smallRadius
        color: b.checked ? (b.inRow ? "transparent" : Theme.accentSoft) : b.hovered ? Theme.pressed : b.inRow ? "transparent" : Theme.hover
        border { width: b.checked && !b.inRow ? 1 : 0; color: Theme.accent }
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        FocusRing { visible: b.visualFocus; anchors.margins: b.inRow ? 0 : -3 }
    }
    WTip { visible: b.hint && b.hovered && !b.down; text: b.hint }
}
