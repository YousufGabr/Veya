import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Share a specific local board to 1+ groups, OR pick a local board from inside a group.
WDialog {
    id: d
    objectName: "shareBoardDialog"
    width: Math.min(480, parent ? parent.width - 32 : 480)

    property string mode: "pickGroups"   // "pickGroups" | "pickBoard"
    property string boardId: ""
    property string boardTitle: ""
    property string targetGroupId: ""
    property string targetGroupName: ""
    property var selectedGroupIds: ({})  // groupId -> bool
    property var existingLinkMap: ({})   // groupId -> { version, upToDate }
    property string pickedBoardId: ""
    property string errorText: ""
    // The board picked for the group is there already, without anything new since.
    readonly property bool pickedUpToDate: {
        Cloud.linksRevision
        if (!visible || mode !== "pickBoard" || !pickedBoardId) return false
        return Cloud.linksForBoard(pickedBoardId).some(l => l.groupId === targetGroupId && !l.hasLocalChanges)
    }

    function openForBoard(bid, btitle) {
        mode = "pickGroups"
        boardId = bid
        boardTitle = btitle
        targetGroupId = ""
        targetGroupName = ""
        selectedGroupIds = ({})
        errorText = ""
        const links = Cloud.linksForBoard(bid)
        const lm = {}
        for (let i = 0; i < links.length; ++i) lm[links[i].groupId] = { version: links[i].version, upToDate: !links[i].hasLocalChanges }
        existingLinkMap = lm
        if (Cloud.signedIn) Cloud.refreshGroups()
        open()
    }

    function openForGroup(gid, gname) {
        mode = "pickBoard"
        boardId = ""
        boardTitle = ""
        targetGroupId = gid
        targetGroupName = gname
        errorText = ""
        pickedBoardId = App.boards.count > 0 ? App.boards.data(App.boards.index(0, 0), Qt.UserRole + 1) : ""
        open()
    }

    function selectedList() {
        const out = []
        for (const k in selectedGroupIds) {
            if (selectedGroupIds[k]) out.push(k)
        }
        return out
    }

    function toggleGroup(gid) {
        const next = Object.assign({}, selectedGroupIds)
        next[gid] = !next[gid]
        selectedGroupIds = next
    }

    title: mode === "pickGroups" ? qsTr("Share “%1”").arg(boardTitle) : qsTr("Share a board to “%1”").arg(targetGroupName)

    Connections {
        target: Cloud
        function onShareFinished(ok) {
            if (!d.opened) return
            if (ok) d.close()
            else d.errorText = Cloud.lastError || qsTr("Upload failed. Please try again.")
        }
    }

    // Mode 1: pick 1+ groups for a board
    Column {
        visible: d.mode === "pickGroups" && !Cloud.transferActive
        width: parent.width
        spacing: 8

        WLabel {
            visible: Cloud.groups.count === 0
            width: parent.width
            subtle: true
            text: qsTr("You are not in any groups yet. Create or join a group in the Groups tab first.")
        }

        WLabel {
            visible: Cloud.groups.count > 0
            width: parent.width
            subtle: true
            text: qsTr("Choose one or more groups to share a snapshot of this board:")
        }

        Repeater {
            model: Cloud.groups
            T.AbstractButton {
                id: gRow
                required property int index
                required property string groupId
                required property string name
                required property int memberCount
                readonly property bool isChecked: Boolean(d.selectedGroupIds[groupId])
                readonly property int linkedVersion: d.existingLinkMap[groupId]?.version ?? 0
                readonly property bool upToDate: d.existingLinkMap[groupId]?.upToDate ?? false
                enabled: !upToDate                 // nothing new to send
                objectName: "shareGroupCheck-" + index
                width: parent.width
                height: 44
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.CheckBox
                Accessible.name: name
                Accessible.checkable: true
                Accessible.checked: isChecked
                onClicked: d.toggleGroup(groupId)

                background: Rectangle {
                    radius: Theme.smallRadius
                    color: gRow.isChecked ? Theme.accentSoft : gRow.hovered ? Theme.hover : Theme.page
                    border { width: 1; color: gRow.isChecked ? Theme.accent : Theme.line }
                    FocusRing { visible: gRow.visualFocus }
                }
                contentItem: Item {
                    Rectangle {
                        id: box
                        width: 20; height: 20; radius: 5
                        anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                        color: gRow.isChecked ? Theme.accent : Theme.surface
                        border { width: gRow.isChecked ? 0 : 1; color: Theme.fieldLine }
                        Icon { visible: gRow.isChecked; anchors.centerIn: parent; name: "check"; size: 14; color: Theme.accentText }
                    }
                    Text {
                        anchors { left: box.right; leftMargin: 10; right: tag.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: gRow.name
                        color: gRow.enabled ? Theme.text : Theme.disabled
                        font { pixelSize: Theme.fontSize; weight: Font.DemiBold }
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                    Text {
                        id: tag
                        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        text: gRow.upToDate
                              ? qsTr("Up to date · v%1").arg(gRow.linkedVersion)
                              : gRow.linkedVersion > 0
                              ? qsTr("Shared · v%1").arg(gRow.linkedVersion)
                              : (gRow.memberCount === 1 ? qsTr("1 member") : qsTr("%1 members").arg(gRow.memberCount))
                        color: gRow.linkedVersion > 0 && !gRow.upToDate ? Theme.accent : Theme.subtle
                        font.pixelSize: Theme.smallFont
                        textFormat: Text.PlainText
                    }
                }
            }
        }
    }

    // Mode 2: pick a local board for a group
    Column {
        visible: d.mode === "pickBoard" && !Cloud.transferActive
        width: parent.width
        spacing: 8

        WLabel {
            visible: App.boards.count === 0
            width: parent.width
            subtle: true
            text: qsTr("You don’t have any local boards yet. Create a board in My Boards first.")
        }

        WLabel {
            visible: App.boards.count > 0
            width: parent.width
            subtle: true
            text: qsTr("Select a local board to share:")
        }

        Repeater {
            model: App.boards
            T.AbstractButton {
                id: bRow
                required property int index
                required property string boardId
                required property string title
                required property string modified
                readonly property bool isSelected: d.pickedBoardId === boardId
                objectName: "sharePickBoard-" + index
                width: parent.width
                height: 44
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.RadioButton
                Accessible.name: title
                Accessible.checkable: true
                Accessible.checked: isSelected
                onClicked: d.pickedBoardId = boardId

                background: Rectangle {
                    radius: Theme.smallRadius
                    color: bRow.isSelected ? Theme.accentSoft : bRow.hovered ? Theme.hover : Theme.page
                    border { width: 1; color: bRow.isSelected ? Theme.accent : Theme.line }
                    FocusRing { visible: bRow.visualFocus }
                }
                contentItem: Item {
                    Icon {
                        id: bIcon
                        anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                        name: "board"; size: 18; color: bRow.isSelected ? Theme.accent : Theme.subtle
                    }
                    Text {
                        anchors { left: bIcon.right; leftMargin: 10; right: bDate.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: bRow.title
                        color: Theme.text
                        font { pixelSize: Theme.fontSize; weight: Font.DemiBold }
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                    Text {
                        id: bDate
                        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        text: bRow.modified
                        color: Theme.subtle
                        font.pixelSize: Theme.smallFont
                        textFormat: Text.PlainText
                    }
                }
            }
        }
    }

    WLabel {
        objectName: "sharePickedUpToDate"
        visible: d.pickedUpToDate && !Cloud.transferActive
        width: parent.width
        subtle: true
        text: qsTr("The group already has the current version of this board.")
    }

    // Upload progress
    Column {
        visible: Cloud.transferActive
        width: parent.width
        spacing: 10
        WLabel { width: parent.width; text: Cloud.transferLabel || qsTr("Uploading…") }
        Rectangle {
            width: parent.width; height: 6; radius: 3; color: Theme.line
            Accessible.role: Accessible.ProgressBar
            Accessible.name: qsTr("Upload progress: %1%").arg(Math.round(Cloud.transferProgress * 100))
            Rectangle { width: parent.width * Cloud.transferProgress; height: 6; radius: 3; color: Theme.accent }
        }
    }

    WLabel {
        objectName: "shareErrorText"
        visible: !Cloud.transferActive && d.errorText.length > 0
        width: parent.width
        color: Theme.danger
        text: d.errorText
    }

    buttons: [
        WButton {
            objectName: "shareCancelBtn"
            text: qsTr("Cancel")
            onClicked: {
                if (Cloud.transferActive) Cloud.cancelTransfer()
                d.close()
            }
        },
        WButton {
            objectName: "shareConfirmBtn"
            highlighted: true
            iconName: "share"
            busy: Cloud.transferActive
            text: busy ? qsTr("Sharing…") : qsTr("Share")
            enabled: !Cloud.transferActive && (d.mode === "pickGroups" ? d.selectedList().length > 0 : d.pickedBoardId.length > 0 && !d.pickedUpToDate)
            onClicked: {
                d.errorText = ""
                if (d.mode === "pickGroups") Cloud.shareLocalBoard(d.boardId, d.selectedList())
                else Cloud.shareLocalBoard(d.pickedBoardId, [d.targetGroupId])
            }
        }
    ]
}
