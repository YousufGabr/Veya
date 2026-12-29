import QtQuick
import Whiteboard.Ui
import ".."

// Non-blocking overlay rendering remote peer cursor pointers and colored name pills in screen coordinates.
Item {
    id: overlay
    objectName: "remoteCursorsOverlay"
    visible: Board.isLiveRoom && !Board.liveEnded
    enabled: false
    clip: true

    Repeater {
        model: Board.liveCursors
        delegate: Item {
            required property var modelData
            x: modelData.x
            y: modelData.y

            Behavior on x { enabled: !App.reducedMotion; NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }
            Behavior on y { enabled: !App.reducedMotion; NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }

            // Cursor dot / pointer marker
            Rectangle {
                width: 10; height: 10; radius: 5
                x: -5; y: -5
                color: modelData.color
                border { width: 2; color: "#ffffff" }
            }

            // Name pill beside cursor
            Rectangle {
                x: 8; y: 6
                width: nameText.implicitWidth + 12
                height: 20
                radius: 10
                color: modelData.color
                Text {
                    id: nameText
                    anchors.centerIn: parent
                    text: modelData.displayName
                    color: "#ffffff"
                    font { pixelSize: 11; weight: Font.DemiBold }
                    textFormat: Text.PlainText
                }
            }
        }
    }
}
