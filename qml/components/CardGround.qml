import QtQuick
import QtQuick.Effects
import ".."

// The ground of a card: a line around it that turns into the gradient of the logo, and a glow, when it is lit.
Item {
    id: root
    property bool lit
    property bool chosen
    readonly property real radius: Theme.radius
    onLitChanged: if (lit) glow.active = true
    Loader {                              // made when it is needed first
        id: glow
        anchors.fill: parent
        active: false
        opacity: root.lit ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        sourceComponent: RectangularShadow { radius: root.radius; offset.y: 6; blur: 22; color: Theme.glow }
    }
    Rectangle { anchors.fill: parent; radius: root.radius; color: Theme.line }
    Rectangle {
        anchors.fill: parent
        radius: root.radius
        gradient: FlowGradient {}
        visible: opacity > 0
        opacity: root.lit || root.chosen ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
    }
    Rectangle {
        property real line: root.chosen ? 2.5 : root.lit ? 1.5 : 1
        Behavior on line { NumberAnimation { duration: Theme.fast } }
        anchors { fill: parent; margins: line }
        radius: root.radius - line
        color: Theme.surface
    }
}
