import QtQuick
import QtQuick.Effects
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
    readonly property bool flowing: highlighted && !danger && enabled
    readonly property color ink: !enabled ? Theme.disabled : danger ? Theme.dangerText : highlighted ? Theme.flowText : Theme.text
    implicitWidth: row.implicitWidth + leftPadding + rightPadding
    implicitHeight: Theme.field
    leftPadding: iconName || busy ? 13 : 18; rightPadding: 18
    font.pixelSize: Theme.fontSize
    font.weight: highlighted ? Font.DemiBold : Font.Normal
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    scale: down ? 0.97 : 1
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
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
        radius: height / 2
        color: !b.enabled ? Theme.hover
             : b.danger ? (b.down || b.hovered ? Theme.dangerHover : Theme.danger)
             : b.down ? Theme.pressed : b.hovered ? Theme.hover : Theme.surface
        gradient: b.flowing ? flow : null
        border { width: b.highlighted || b.danger || !b.enabled ? 0 : 1; color: b.hovered ? Theme.accent : Theme.line }
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        Behavior on border.color { ColorAnimation { duration: Theme.fast } }
        FlowGradient { id: flow }
        Loader {                              // the glow, made when it is needed first
            z: -1
            anchors.fill: parent
            property bool used
            readonly property bool wanted: b.flowing && b.hovered && !b.down
            onWantedChanged: if (wanted) used = true
            active: used && b.flowing
            opacity: wanted ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
            sourceComponent: RectangularShadow { radius: height / 2; offset.y: 4; blur: 16; color: Theme.glow }
        }
        Rectangle {                           // light while the pointer is on it, shade while it is pressed
            anchors.fill: parent
            visible: b.flowing
            radius: parent.radius
            color: b.down ? Theme.ink : "white"
            opacity: b.down ? 0.12 : b.hovered ? 0.2 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        }
        FocusRing { visible: b.visualFocus }
    }
    WTip { visible: b.hint && b.hovered && !b.down; text: b.hint }
}
