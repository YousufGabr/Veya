import QtQuick
import Whiteboard.Ui
import "components"

// Shown when copying a shared board or live room that already has a local copy in My Boards.
WDialog {
    id: d
    property string kind
    property string groupId
    property string sharedBoardId
    property string existingLocalId
    property string existingTitle
    objectName: "copyConflictDialog"
    title: qsTr("Already in My Boards")
    width: Math.min(540, parent ? parent.width - 32 : 540)

    Connections {
        target: Cloud
        function onCopyConflictDetected(gid, bid, existingId, existingTitle) {
            d.kind = "shared"
            d.groupId = gid
            d.sharedBoardId = bid
            d.existingLocalId = existingId
            d.existingTitle = existingTitle
            d.open()
        }
    }
    Connections {
        target: Board
        function onCopyConflictDetected(existingId, existingTitle) {
            d.kind = "live"
            d.groupId = ""
            d.sharedBoardId = ""
            d.existingLocalId = existingId
            d.existingTitle = existingTitle
            d.open()
        }
    }

    WLabel {
        width: parent.width
        text: qsTr("You already have a copy of this board in My Boards (\"%1\"). Do you want to replace the current copy or create another copy?").arg(d.existingTitle)
    }

    buttons: [
        WButton {
            objectName: "copyConflictCancel"
            text: qsTr("Cancel")
            onClicked: d.close()
        },
        WButton {
            objectName: "copyConflictNew"
            text: qsTr("Create another copy")
            onClicked: {
                d.close()
                if (d.kind === "shared")
                    Cloud.copySharedBoardResolved(d.groupId, d.sharedBoardId, false, "")
                else
                    Board.copyLiveRoomToLocalResolved(false, "")
            }
        },
        WButton {
            objectName: "copyConflictReplace"
            highlighted: true
            text: qsTr("Replace current copy")
            onClicked: {
                d.close()
                if (d.kind === "shared")
                    Cloud.copySharedBoardResolved(d.groupId, d.sharedBoardId, true, d.existingLocalId)
                else
                    Board.copyLiveRoomToLocalResolved(true, d.existingLocalId)
            }
        }
    ]
}
