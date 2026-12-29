import QtQuick
import Whiteboard.Ui
import ".."

// Non-blocking overlay showing colored edit-lock outlines and "<Name> is editing..." pills over locked objects.
Item {
    id: overlay
    objectName: "lockBadgeOverlay"
    visible: Board.isLiveRoom && !Board.liveEnded
    enabled: false
    clip: true

    Repeater {
        model: Board.liveLocks
        delegate: Item {
            required property var modelData
            x: modelData.x - 4
            y: modelData.y - 4
            width: Math.max(24, modelData.width + 8)
            height: Math.max(24, modelData.height + 8)

            Rectangle {
                anchors.fill: parent
                radius: 6
                color: "transparent"
                border { width: 2; color: modelData.color }
            }

            Rectangle {
                anchors { left: parent.left; bottom: parent.top; bottomMargin: 4 }
                width: badgeText.implicitWidth + 12
                height: 20
                radius: 10
                color: modelData.color
                Text {
                    id: badgeText
                    anchors.centerIn: parent
                    text: qsTr("%1 is editing…").arg(modelData.ownerName)
                    color: "#ffffff"
                    font { pixelSize: 11; weight: Font.DemiBold }
                    textFormat: Text.PlainText
                }
            }
        }
    }
}
