import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Groups tab inside HomeScreen: signed-out friendly empty state or grid of user's groups.
Item {
    id: view
    objectName: "groupsView"
    readonly property bool narrow: width < 760
    property Reveal reveal: Reveal {}

    // Signed-out empty state
    Column {
        objectName: "groupsSignedOut"
        visible: !Cloud.signedIn
        anchors.centerIn: parent
        width: Math.min(440, parent.width - 48)
        spacing: 14
        opacity: view.reveal.part(60)
        transform: Translate { y: (1 - view.reveal.part(60)) * 22 }

        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            name: "users"
            size: 72
            color: Theme.faint
        }
        WLabel {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            font { pixelSize: Theme.titleFont; weight: Font.DemiBold }
            text: qsTr("Sign in to share whiteboards with groups")
        }
        WLabel {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            color: Theme.subtle
            text: qsTr("Create private invite-only groups, share snapshots of your boards, and copy boards shared by teammates.")
        }
        WButton {
            objectName: "groupsSignIn"
            anchors.horizontalCenter: parent.horizontalCenter
            highlighted: true
            iconName: "user"
            busy: Cloud.signingIn
            text: Cloud.signingIn ? qsTr("Cancel sign in") : qsTr("Sign in")
            enabled: Cloud.configured
            onClicked: Cloud.signingIn ? Cloud.cancelSignIn() : Cloud.signIn()
        }
    }

    // Signed-in content
    Item {
        visible: Cloud.signedIn
        anchors.fill: parent

        Item {
            id: actionBar
            anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 32; rightMargin: 32; topMargin: 12 }
            height: Theme.field
            opacity: view.reveal.part(0)

            WLabel {
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                subtle: true
                text: Cloud.groups.count === 1 ? qsTr("1 group") : qsTr("%1 groups").arg(Cloud.groups.count)
            }

            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.gap
                WButton {
                    objectName: "joinGroupBtn"
                    iconName: "link"
                    text: qsTr("Join with code")
                    onClicked: groupDialog.openJoin()
                }
                WButton {
                    objectName: "createGroupBtn"
                    highlighted: true
                    iconName: "plus"
                    text: qsTr("Create group")
                    onClicked: groupDialog.openCreate()
                }
            }
        }

        GridView {
            id: grid
            objectName: "groupsGrid"
            anchors { left: parent.left; right: parent.right; top: actionBar.bottom; bottom: parent.bottom; leftMargin: 24; rightMargin: 24; topMargin: 14 }
            readonly property int columns: Math.max(1, Math.floor(width / 280))
            cellWidth: Math.floor(width / columns)
            cellHeight: 140
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: Cloud.groups
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Groups")

            delegate: Item {
                id: cell
                required property int index
                required property string groupId
                required property string name
                required property string myRole
                required property int myRoleRank
                required property int memberCount
                required property int boardCount
                required property string updatedAt

                width: grid.cellWidth
                height: grid.cellHeight
                readonly property real there: view.reveal.part(50 + Math.min(index, 9) * 28)
                opacity: there
                layer.enabled: there < 1
                transform: Translate { y: (1 - cell.there) * 22 }

                T.AbstractButton {
                    id: card
                    objectName: "groupCard-" + cell.index
                    anchors { fill: parent; margins: 8 }
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    Accessible.role: Accessible.ListItem
                    Accessible.name: qsTr("%1, %2 members, %3 boards").arg(cell.name).arg(cell.memberCount).arg(cell.boardCount)
                    onClicked: Cloud.openGroup(cell.groupId)

                    scale: down ? 0.985 : hovered ? 1.012 : 1
                    Behavior on scale { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
                    background: CardGround { lit: card.hovered; FocusRing { visible: card.visualFocus } }

                    contentItem: Item {
                        anchors { fill: parent; margins: 16 }

                        Row {
                            id: topRow
                            anchors { left: parent.left; right: parent.right; top: parent.top }
                            spacing: 8

                            Text {
                                width: parent.width - roleBadge.width - 8
                                text: cell.name
                                color: Theme.text
                                font { pixelSize: Theme.titleFont - 2; weight: Font.DemiBold }
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Rectangle {
                                id: roleBadge
                                width: roleText.implicitWidth + 14
                                height: 22
                                radius: 11
                                color: cell.myRoleRank >= 2 ? Theme.accentSoft : Theme.hover
                                anchors.verticalCenter: parent.verticalCenter
                                Text {
                                    id: roleText
                                    anchors.centerIn: parent
                                    text: cell.myRole === "owner" ? qsTr("Owner") : cell.myRole === "admin" ? qsTr("Admin") : qsTr("Member")
                                    color: cell.myRoleRank >= 2 ? Theme.accent : Theme.subtle
                                    font { pixelSize: 11; weight: Font.DemiBold }
                                    textFormat: Text.PlainText
                                }
                            }
                        }

                        Row {
                            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                            spacing: 16

                            Row {
                                spacing: 5
                                Icon { name: "users"; size: 15; color: Theme.subtle; anchors.verticalCenter: parent.verticalCenter }
                                Text {
                                    text: cell.memberCount === 1 ? qsTr("1 member") : qsTr("%1 members").arg(cell.memberCount)
                                    color: Theme.subtle
                                    font.pixelSize: Theme.smallFont
                                    textFormat: Text.PlainText
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                            Row {
                                spacing: 5
                                Icon { name: "board"; size: 15; color: Theme.subtle; anchors.verticalCenter: parent.verticalCenter }
                                Text {
                                    text: cell.boardCount === 1 ? qsTr("1 board") : qsTr("%1 boards").arg(cell.boardCount)
                                    color: Theme.subtle
                                    font.pixelSize: Theme.smallFont
                                    textFormat: Text.PlainText
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                    }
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
            objectName: "groupsLoading"
            visible: Cloud.groups.count === 0 && Cloud.busy
            anchors.centerIn: grid
            text: qsTr("Loading groups…")
        }

        Column {
            objectName: "groupsEmpty"
            visible: Cloud.groups.count === 0 && !Cloud.busy
            anchors.centerIn: grid
            width: Math.min(420, grid.width - 32)
            spacing: 14

            Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "users"; size: 64; color: Theme.faint }
            WLabel {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                font { pixelSize: Theme.titleFont; weight: Font.DemiBold }
                text: qsTr("No groups yet")
            }
            WLabel {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                color: Theme.subtle
                text: qsTr("Create a private group for your team or join an existing group with an invite code.")
            }
        }
    }

    CreateJoinGroupDialog { id: groupDialog }
}
