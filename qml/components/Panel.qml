import QtQuick
import QtQuick.Effects
import ".."

// A rounded surface with a soft shadow that keeps presses away from the canvas. Bars are rounded completely.
Item {
    property bool blocksCanvas: true
    property alias color: surface.color
    property alias radius: surface.radius
    default property alias content: surface.data
    RectangularShadow {
        anchors.fill: surface
        radius: surface.radius
        offset.y: 6
        blur: 28
        color: Theme.shadow
    }
    Rectangle {
        id: surface
        anchors.fill: parent
        radius: height < 80 ? height / 2 : Theme.radius
        color: Theme.surface
        border { width: 1; color: Theme.line }
    }
}
