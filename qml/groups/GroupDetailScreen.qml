import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Full screen for browsing and managing a single private group and its shared boards.
FocusScope {
    id: screen
    objectName: "groupDetail"
    readonly property bool narrow: width < 820
    readonly property int myRoleRank: Cloud.currentGroup.myRoleRank ?? 0
    readonly property bool canManageGroup: myRoleRank >= 1
    property bool renamingGroup: false

    function startRename() {
        if (!canManageGroup) return
        renamingGroup = true
        renameField.text = Cloud.currentGroup.name || ""
        renameField.forceActiveFocus()
        renameField.selectAll()
    }
    function finishRename(keep) {
        if (!renamingGroup) return
        renamingGroup = false
        if (keep && renameField.text.trim().length > 0 && renameField.text.trim() !== Cloud.currentGroup.name) {
            Cloud.renameGroup(Cloud.currentGroup.id, renameField.text.trim())
        }
    }

    Rectangle { anchors.fill: parent; color: Theme.page; property bool blocksCanvas: true }
    Keys.onEscapePressed: {
        if (renamingGroup) finishRename(false)
        else Cloud.closeGroup()
    }

    // Row 1: Back, group title (+ rename), role badge, Members & Invites, Share board
    Item {
        id: topBar
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 24; rightMargin: 28; topMargin: 20 }
        height: 40

        Row {
            id: leftCluster
            anchors { left: parent.left; right: rightCluster.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 8

            WIconButton {
                objectName: "groupBack"
                iconName: "back"
                hint: qsTr("Back to Groups")
                anchors.verticalCenter: parent.verticalCenter
                onClicked: Cloud.closeGroup()
            }

            T.AbstractButton {
                id: titleBtn
                objectName: "groupTitle"
                visible: !screen.renamingGroup
                width: Math.min(titleMeasure.implicitWidth + 16, Math.max(80, leftCluster.width - 130))
                height: 36
                anchors.verticalCenter: parent.verticalCenter
                hoverEnabled: screen.canManageGroup
                enabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: screen.canManageGroup ? Accessible.Button : Accessible.Heading
                Accessible.name: screen.canManageGroup ? qsTr("Rename group: %1").arg(Cloud.currentGroup.name || "") : (Cloud.currentGroup.name || "")
                onClicked: if (screen.canManageGroup) screen.startRename()

                Text { id: titleMeasure; visible: false; text: Cloud.currentGroup.name || ""; font { pixelSize: 22; weight: Font.DemiBold } }
                background: Rectangle {
                    radius: Theme.smallRadius
                    color: screen.canManageGroup && titleBtn.hovered ? Theme.hover : "transparent"
                    FocusRing { visible: titleBtn.visualFocus }
                }
                contentItem: Text {
                    leftPadding: 8; rightPadding: 8
                    text: Cloud.currentGroup.name || ""
                    color: Theme.text
                    font: titleMeasure.font
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }

            WTextField {
                id: renameField
                objectName: "groupRenameField"
                visible: screen.renamingGroup
                width: Math.min(240, Math.max(120, leftCluster.width - 130))
                anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Group name")
                maximumLength: 80
                onAccepted: screen.finishRename(true)
                onActiveFocusChanged: if (!activeFocus) screen.finishRename(true)
                Keys.onEscapePressed: screen.finishRename(false)
            }

            Rectangle {
                visible: !screen.narrow && !screen.renamingGroup
                width: roleLbl.implicitWidth + 14
                height: 22
                radius: 11
                color: screen.myRoleRank >= 2 ? Theme.accentSoft : Theme.hover
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    id: roleLbl
                    anchors.centerIn: parent
                    text: Cloud.currentGroup.myRoleLabel || ""
                    color: screen.myRoleRank >= 2 ? Theme.accent : Theme.subtle
                    font { pixelSize: 11; weight: Font.DemiBold }
                    textFormat: Text.PlainText
                }
            }
        }

        Row {
            id: rightCluster
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.gap

            WButton {
                objectName: "groupMembersBtn"
                iconName: "users"
                text: screen.narrow ? qsTr("Members") : qsTr("Members & Invites")
                onClicked: membersDialog.open()
            }
            WButton {
                objectName: "groupShareBtn"
                highlighted: true
                iconName: "share"
                enabled: !Cloud.transferActive
                text: screen.narrow ? qsTr("Share") : qsTr("Share board")
                onClicked: shareDialog.openForGroup(Cloud.currentGroup.id, Cloud.currentGroup.name)
            }
        }
    }

    // Row 2: Search & Sort
    Item {
        id: filterBar
        anchors { left: parent.left; right: parent.right; top: topBar.bottom; leftMargin: 32; rightMargin: 28; topMargin: 14 }
        height: Theme.field

        WTextField {
            id: searchField
            objectName: "groupSearch"
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            width: Math.min(280, Math.max(150, filterBar.width - sortSeg.width - 16))
            iconName: "search"
            placeholderText: qsTr("Search shared boards")
            text: Cloud.boardSearch
            onTextChanged: Cloud.boardSearch = text
            Keys.onEscapePressed: { text = ""; grid.forceActiveFocus() }
        }

        WSegments {
            id: sortSeg
            objectName: "groupSort"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: screen.narrow ? 252 : 282
            name: qsTr("Sort shared boards")
            options: [
                { value: "updated", text: qsTr("By date") },
                { value: "likes", text: qsTr("Most liked") },
                { value: "name", text: qsTr("By name") }
            ]
            value: Cloud.boardSort
            onChosen: v => Cloud.boardSort = v
        }
    }

    // Active transfer banner
    Rectangle {
        id: transferBar
        visible: Cloud.transferActive
        anchors { left: parent.left; right: parent.right; top: filterBar.bottom; leftMargin: 32; rightMargin: 28; topMargin: 10 }
        height: visible ? 44 : 0
        radius: Theme.smallRadius
        color: Theme.surface
        border { width: 1; color: Theme.line }

        Row {
            anchors { fill: parent; leftMargin: 12; rightMargin: 8 }
            spacing: 12
            Spinner { anchors.verticalCenter: parent.verticalCenter }
            WLabel {
                text: Cloud.transferLabel || qsTr("Transferring…")
                anchors.verticalCenter: parent.verticalCenter
            }
            Rectangle {
                width: Math.max(80, transferBar.width - 310)
                height: 6
                radius: 3
                color: Theme.line
                anchors.verticalCenter: parent.verticalCenter
                Rectangle { width: parent.width * Cloud.transferProgress; height: 6; radius: 3; color: Theme.accent }
            }
            WButton {
                height: 28
                text: qsTr("Cancel")
                anchors.verticalCenter: parent.verticalCenter
                onClicked: Cloud.cancelTransfer()
            }
        }
    }

    // Grid of shared boards
    GridView {
        id: grid
        objectName: "sharedBoardsGrid"
        anchors {
            left: parent.left; right: parent.right
            top: transferBar.visible ? transferBar.bottom : filterBar.bottom
            bottom: parent.bottom
            leftMargin: 24; rightMargin: 24; topMargin: 14
        }
        readonly property int columns: Math.max(1, Math.floor(width / 270))
        cellWidth: Math.floor(width / columns)
        cellHeight: Math.round((cellWidth - 32) * 0.56) + 124
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: Cloud.sharedBoards
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Shared boards")

        delegate: Item {
            id: cell
            required property int index
            required property string boardId
            required property string groupId
            required property string ownerId
            required property string ownerName
            required property string title
            required property string thumbnailUrl
            required property int version
            required property int likeCount
            required property bool likedByMe
            required property string updatedAt

            width: grid.cellWidth
            height: grid.cellHeight

            SharedBoardCard {
                anchors { fill: parent; margins: 8 }
                index: cell.index
                boardId: cell.boardId
                groupId: cell.groupId
                ownerId: cell.ownerId
                ownerName: cell.ownerName
                title: cell.title
                thumbnailUrl: cell.thumbnailUrl
                version: cell.version
                likeCount: cell.likeCount
                likedByMe: cell.likedByMe
                updatedAt: cell.updatedAt
                onMenuRequested: from => {
                    sharedCardMenu.boardId = cell.boardId
                    sharedCardMenu.groupId = cell.groupId
                    sharedCardMenu.ownerId = cell.ownerId
                    sharedCardMenu.boardTitle = cell.title
                    sharedCardMenu.toggle(from)
                }
                onLikersRequested: from => {
                    Cloud.loadLikers(cell.groupId, cell.boardId)
                    likersPopup.toggle(from)
                }
                onCopyRequested: Cloud.copySharedBoard(cell.groupId, cell.boardId)
            }
        }

        WScrollBar {
            orientation: Qt.Vertical
            parent: grid
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            size: grid.visibleArea.heightRatio
            position: grid.visibleArea.yPosition
            onPositionChanged: if (pressed) grid.contentY = position * grid.contentHeight + grid.originY
        }
    }

    LoadingRow {
        objectName: "groupBoardsLoading"
        visible: Cloud.boardsLoading && Cloud.sharedBoards.count === 0
        anchors.centerIn: grid
        text: qsTr("Loading shared boards…")
    }

    // Empty state
    Column {
        objectName: "groupBoardsEmpty"
        visible: Cloud.sharedBoards.count === 0 && !Cloud.boardsLoading
        anchors.centerIn: grid
        width: Math.min(420, grid.width - 32)
        spacing: 14

        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            name: Cloud.boardSearch.trim().length > 0 ? "search" : "board"
            size: 64
            color: Theme.faint
        }
        WLabel {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            font { pixelSize: Theme.titleFont; weight: Font.DemiBold }
            text: Cloud.boardSearch.trim().length > 0 ? qsTr("No shared boards match your search") : qsTr("No shared boards yet")
        }
        WLabel {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            color: Theme.subtle
            text: Cloud.boardSearch.trim().length > 0
                  ? qsTr("Try a different search term.")
                  : qsTr("Share one of your local whiteboards with this group to get started.")
        }
        WButton {
            visible: Cloud.boardSearch.trim().length === 0
            anchors.horizontalCenter: parent.horizontalCenter
            highlighted: true
            iconName: "share"
            enabled: !Cloud.transferActive
            text: qsTr("Share board")
            onClicked: shareDialog.openForGroup(Cloud.currentGroup.id, Cloud.currentGroup.name)
        }
    }

    // Popups & dialogs
    LikersPopup { id: likersPopup }

    WPopup {
        id: sharedCardMenu
        objectName: "sharedCardMenuPopup"
        property string boardId: ""
        property string groupId: ""
        property string ownerId: ""
        property string boardTitle: ""
        readonly property bool canRemove: ownerId === Cloud.user.id || screen.myRoleRank >= 1
        exclusive: true
        name: qsTr("Shared board")
        padding: 6
        contentWidth: 220
        contentItem: Column {
            WMenuRow {
                objectName: "sharedMenuPreview"
                iconName: "board"
                enabled: !Cloud.transferActive
                text: qsTr("Preview")
                onClicked: { sharedCardMenu.close(); Cloud.openPreview(sharedCardMenu.groupId, sharedCardMenu.boardId) }
            }
            WMenuRow {
                objectName: "sharedMenuCopy"
                iconName: "copy"
                enabled: !Cloud.transferActive
                text: qsTr("Copy to My Boards")
                onClicked: { sharedCardMenu.close(); Cloud.copySharedBoard(sharedCardMenu.groupId, sharedCardMenu.boardId) }
            }
            WMenuRow {
                objectName: "sharedMenuRemove"
                visible: sharedCardMenu.canRemove
                danger: true
                iconName: "trash"
                text: qsTr("Remove from group")
                onClicked: {
                    sharedCardMenu.close()
                    removeBoardDialog.boardId = sharedCardMenu.boardId
                    removeBoardDialog.groupId = sharedCardMenu.groupId
                    removeBoardDialog.boardTitle = sharedCardMenu.boardTitle
                    removeBoardDialog.open()
                }
            }
        }
    }

    WDialog {
        id: removeBoardDialog
        objectName: "removeSharedBoardDialog"
        property string boardId: ""
        property string groupId: ""
        property string boardTitle: ""
        title: qsTr("Remove “%1”?").arg(boardTitle)
        WLabel {
            width: parent.width
            text: qsTr("This removes the shared board from the group. Local copies on members’ computers are not affected.")
        }
        buttons: [
            WButton { text: qsTr("Cancel"); onClicked: removeBoardDialog.close() },
            WButton {
                objectName: "confirmRemoveSharedBoard"
                danger: true
                text: qsTr("Remove")
                onClicked: {
                    removeBoardDialog.close()
                    Cloud.deleteSharedBoard(removeBoardDialog.groupId, removeBoardDialog.boardId)
                }
            }
        ]
    }

    MembersDialog {
        id: membersDialog
        onOpenInvitesRequested: inviteDialog.open()
    }
    InviteDialog { id: inviteDialog }
    ShareBoardDialog { id: shareDialog }
}
