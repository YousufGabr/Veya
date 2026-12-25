import QtQuick
import QtQuick.Templates as T
import ".."

T.AbstractButton {
    id: b
    property string iconName
    property string hint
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
            Icon { visible: b.iconName; name: b.iconName; size: 18; color: b.checked ? Theme.accent : Theme.text; anchors.verticalCenter: parent.verticalCenter }
            Text { visible: b.text; text: b.text; font: b.font; color: b.checked ? Theme.accent : Theme.text; anchors.verticalCenter: parent.verticalCenter }
        }
    }
    background: Rectangle {
        radius: 6
        color: b.checked ? Theme.surface : b.hovered ? Theme.pressed : "transparent"
        border { width: b.checked ? 1 : 0; color: Theme.accent }
        FocusRing { visible: b.visualFocus }
    }
    WTip { visible: b.hint && b.hovered && !b.down; text: b.hint }
}
