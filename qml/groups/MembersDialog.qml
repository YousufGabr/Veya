import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Member list, role management (Owner), remove member (Owner/Admin), Leave or Delete group.
WDialog {
    id: d
    objectName: "membersDialog"
    signal openInvitesRequested()

    width: Math.min(540, parent ? parent.width - 32 : 540)
    readonly property int myRank: Cloud.currentGroup.myRoleRank ?? 0
    readonly property bool isOwner: myRank >= 2
    readonly property bool isAdmin: myRank >= 1

    title: qsTr("Members (%1 / 100)").arg(Cloud.members.length)
    onAboutToShow: {
        if (Cloud.currentGroup.id) Cloud.loadMembers(Cloud.currentGroup.id)
    }

    Row {
        visible: d.isAdmin
        width: parent.width
        spacing: Theme.gap
        WButton {
            objectName: "openInvitesBtn"
            highlighted: true
            iconName: "link"
            text: qsTr("Invite codes…")
            onClicked: { d.close(); d.openInvitesRequested() }
        }
    }

    LoadingRow { visible: Cloud.membersLoading && Cloud.members.length === 0 }

    Column {
        objectName: "membersList"
        width: parent.width
        spacing: 8

        Repeater {
            model: Cloud.members
            Rectangle {
                required property var modelData
                required property int index
                readonly property bool isSelf: modelData.userId === Cloud.user.id
                readonly property int targetRank: modelData.roleRank ?? 0
                readonly property bool canChangeRole: d.isOwner && !isSelf && targetRank < 2
                readonly property bool canRemove: !isSelf && ((d.isOwner && targetRank < 2) || (d.isAdmin && targetRank === 0))

                width: parent.width
                height: 52
                radius: Theme.smallRadius
                color: Theme.page
                border { width: 1; color: Theme.line }

                Item {
                    anchors { fill: parent; leftMargin: 12; rightMargin: 8 }
                    Rectangle {
                        id: av
                        width: 32; height: 32; radius: 16
                        color: Theme.accentSoft
                        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                        Text {
                            anchors.centerIn: parent
                            text: Cloud.initials(modelData.displayName || "?")
                            color: Theme.accent
                            font { pixelSize: 12; weight: Font.DemiBold }
                            textFormat: Text.PlainText
                        }
                    }

                    Column {
                        anchors { left: av.right; leftMargin: 10; right: acts.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Text {
                            width: parent.width
                            text: isSelf ? qsTr("%1 (You)").arg(modelData.displayName) : modelData.displayName
                            color: Theme.text
                            font { pixelSize: Theme.fontSize; weight: Font.DemiBold }
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }
                        Text {
                            width: parent.width
                            text: modelData.roleLabel + (modelData.joinedAt ? " · " + modelData.joinedAt : "")
                            color: Theme.subtle
                            font.pixelSize: Theme.smallFont
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }
                    }

                    Row {
                        id: acts
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        spacing: 4
                        WButton {
                            objectName: "roleBtn-" + index
                            visible: canChangeRole
                            height: 30
                            leftPadding: 10; rightPadding: 10
                            text: targetRank === 1 ? qsTr("Demote") : qsTr("Make admin")
                            onClicked: Cloud.setMemberRole(Cloud.currentGroup.id, modelData.userId,
                                                           targetRank === 1 ? "member" : "admin")
                        }
                        WIconButton {
                            objectName: "removeMemberBtn-" + index
                            visible: canRemove
                            width: 32; height: 32
                            iconName: "trash"
                            iconColor: Theme.danger
                            hint: qsTr("Remove %1").arg(modelData.displayName)
                            onClicked: Cloud.removeMember(Cloud.currentGroup.id, modelData.userId)
                        }
                    }
                }
            }
        }
    }

    buttons: [
        WButton {
            objectName: "deleteGroupBtn"
            visible: d.isOwner
            danger: true
            text: qsTr("Delete group…")
            onClicked: { d.close(); deleteGroupConfirm.open() }
        },
        WButton {
            objectName: "leaveGroupBtn"
            visible: !d.isOwner
            danger: true
            text: qsTr("Leave group")
            onClicked: { d.close(); leaveGroupConfirm.open() }
        },
        WButton {
            objectName: "membersCloseBtn"
            text: qsTr("Close")
            onClicked: d.close()
        }
    ]

    WDialog {
        id: deleteGroupConfirm
        objectName: "deleteGroupConfirmDialog"
        title: qsTr("Delete “%1”?").arg(Cloud.currentGroup.name || "")
        WLabel {
            width: parent.width
            text: qsTr("All shared boards, likes, and invites in this group will be permanently deleted. Local copies on members’ computers are not affected.")
        }
        buttons: [
            WButton { text: qsTr("Cancel"); onClicked: deleteGroupConfirm.close() },
            WButton {
                objectName: "confirmDeleteGroup"
                danger: true
                text: qsTr("Delete group")
                onClicked: {
                    deleteGroupConfirm.close()
                    Cloud.deleteGroup(Cloud.currentGroup.id)
                }
            }
        ]
    }

    WDialog {
        id: leaveGroupConfirm
        objectName: "leaveGroupConfirmDialog"
        title: qsTr("Leave “%1”?").arg(Cloud.currentGroup.name || "")
        WLabel {
            width: parent.width
            text: qsTr("You will lose access to shared boards in this group unless invited again.")
        }
        buttons: [
            WButton { text: qsTr("Cancel"); onClicked: leaveGroupConfirm.close() },
            WButton {
                objectName: "confirmLeaveGroup"
                danger: true
                text: qsTr("Leave group")
                onClicked: {
                    leaveGroupConfirm.close()
                    Cloud.leaveGroup(Cloud.currentGroup.id)
                }
            }
        ]
    }
}
