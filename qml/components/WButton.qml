import QtQuick
import QtQuick.Templates as T
import ".."

// A button with text, and an icon if wanted. "busy" shows a turning circle in place of the icon; whether it can
// be pressed meanwhile is up to "enabled".
T.Button {
    id: b
    property string iconName
    property bool danger
    property bool busy
    property string hint
    readonly property color ink: !enabled ? Theme.disabled : danger ? Theme.dangerText : highlighted ? Theme.accentText : Theme.text
    implicitWidth: row.implicitWidth + leftPadding + rightPadding
    implicitHeight: Theme.field
    leftPadding: iconName || busy ? 12 : 16; rightPadding: 16
    font.pixelSize: Theme.fontSize
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.description: hint
    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8
            Spinner { visible: b.busy; color: b.enabled ? b.ink : Theme.accent; anchors.verticalCenter: parent.verticalCenter }
            Icon { visible: b.iconName && !b.busy; name: b.iconName; size: 18; color: b.ink; anchors.verticalCenter: parent.verticalCenter }
            Text { text: b.text; font: b.font; color: b.ink; anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText }
        }
    }
    background: Rectangle {
        radius: Theme.smallRadius
        color: !b.enabled ? Theme.hover
             : b.danger ? (b.down || b.hovered ? Theme.dangerHover : Theme.danger)
             : b.highlighted ? (b.down ? Theme.accentPressed : b.hovered ? Theme.accentHover : Theme.accent)
             : b.down ? Theme.pressed : b.hovered ? Theme.hover : Theme.surface
        border { width: b.highlighted || b.danger || !b.enabled ? 0 : 1; color: Theme.fieldLine }
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        FocusRing { visible: b.visualFocus }
    }
    WTip { visible: b.hint && b.hovered && !b.down; text: b.hint }
}
