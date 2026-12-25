import QtQuick
import QtQuick.Effects
import ".."

// A white, rounded surface with a soft shadow that keeps presses away from the canvas.
Item {
    property bool blocksCanvas: true
    property alias color: surface.color
    property alias radius: surface.radius
    default property alias content: surface.data
    RectangularShadow {
        anchors.fill: surface
        radius: surface.radius
        offset.y: 3
        blur: 18
        color: Theme.shadow
    }
    Rectangle {
        id: surface
        anchors.fill: parent
        radius: Theme.radius
        color: Theme.surface
        border { width: 1; color: Theme.line }
    }
}
