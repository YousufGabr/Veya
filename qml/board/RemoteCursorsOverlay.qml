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

    // The positions already come at screen rate (LiveMotion). The number as the model keeps the items: with the
    // list itself, each movement would build all of them again.
    readonly property var cursors: Board.liveCursors

    Repeater {
        model: overlay.cursors.length
        delegate: Item {
            required property int index
            readonly property var modelData: overlay.cursors[index] ?? { x: 0, y: 0, color: "transparent", displayName: "" }
            x: modelData.x
            y: modelData.y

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
