import QtQuick
import ".."

// Follows the corners of what it surrounds.
Rectangle {
    anchors { fill: parent; margins: -3 }
    radius: (parent && parent.radius !== undefined ? parent.radius : Theme.smallRadius) + 3
    color: "transparent"
    border { width: 2; color: Theme.accent }
}
