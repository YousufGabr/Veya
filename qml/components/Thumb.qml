import QtQuick
import QtQuick.Effects
import ".."

// The picture of a board with rounded corners.
Item {
    id: root
    property alias source: image.source
    readonly property alias status: image.status
    property bool symbol: image.status !== Image.Ready
    readonly property real radius: Theme.radius - 7
    Rectangle { anchors.fill: parent; radius: root.radius; color: Theme.page }
    Icon { anchors.centerIn: parent; visible: root.symbol; name: "board"; size: 40; color: Theme.faint }
    Image {
        id: image
        anchors.fill: parent
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        smooth: true; mipmap: true
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        layer.enabled: status === Image.Ready
        layer.smooth: true
        layer.effect: MultiEffect { maskEnabled: true; maskSource: shape; maskThresholdMin: 0.5; maskSpreadAtMin: 1 }
    }
    Item {
        id: shape
        anchors.fill: parent
        visible: false
        layer.enabled: image.status === Image.Ready
        Rectangle { anchors.fill: parent; radius: root.radius; color: "black" }
    }
}
