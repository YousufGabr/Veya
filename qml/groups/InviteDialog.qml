import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Dialog to create, copy, and revoke invite links for the current group (Owner/Admin).
WDialog {
    id: d
    objectName: "inviteDialog"
    width: Math.min(520, parent ? parent.width - 32 : 520)
    title: qsTr("Invite links")

    property int expiresHours: 168  // 7 days
    property int maxUses: 0         // unlimited

    onAboutToShow: {
        if (Cloud.currentGroup.id) Cloud.loadInvites(Cloud.currentGroup.id)
    }

    WLabel {
        width: parent.width
        subtle: true
        text: qsTr("Anyone with an active invite code can join “%1” (up to 100 members).").arg(Cloud.currentGroup.name || "")
    }

    Row {
        width: parent.width
        spacing: Theme.gap
        WComboBox {
            objectName: "inviteExpiryCombo"
            width: Math.floor((parent.width - Theme.gap) / 2)
            name: qsTr("Invite expiration")
            model: [
                { value: 24, text: qsTr("Expires in 24 hours") },
                { value: 168, text: qsTr("Expires in 7 days") },
                { value: 720, text: qsTr("Expires in 30 days") }
            ]
            value: d.expiresHours
            onChosen: v => d.expiresHours = v
        }
        WComboBox {
            objectName: "inviteMaxUsesCombo"
            width: parent.width - Math.floor((parent.width - Theme.gap) / 2) - Theme.gap
            name: qsTr("Maximum uses")
            model: [
                { value: 0, text: qsTr("Unlimited uses") },
                { value: 1, text: qsTr("1 use") },
                { value: 5, text: qsTr("5 uses") },
                { value: 25, text: qsTr("25 uses") }
            ]
            value: d.maxUses
            onChosen: v => d.maxUses = v
        }
    }

    WButton {
        objectName: "createInviteBtn"
        highlighted: true
        iconName: "plus"
        text: qsTr("Create invite")
        enabled: Boolean(Cloud.currentGroup.id)
        onClicked: Cloud.createInvite(Cloud.currentGroup.id, d.expiresHours, d.maxUses)
    }

    Rectangle { width: parent.width; height: 1; color: Theme.line }

    LoadingRow { visible: Cloud.invitesLoading && Cloud.invites.length === 0 }

    WLabel {
        objectName: "invitesEmpty"
        visible: Cloud.invites.length === 0 && !Cloud.invitesLoading
        width: parent.width
        subtle: true
        text: qsTr("No active invites yet.")
    }

    Column {
        objectName: "invitesList"
        visible: Cloud.invites.length > 0
        width: parent.width
        spacing: 8

        Repeater {
            model: Cloud.invites
            Rectangle {
                required property var modelData
                required property int index
                width: parent.width
                height: invRow.implicitHeight + 16
                radius: Theme.smallRadius
                color: Theme.page
                border { width: 1; color: Theme.line }

                Item {
                    id: invRow
                    anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: 12; rightMargin: 8 }
                    implicitHeight: Math.max(invMeta.implicitHeight, invBtns.implicitHeight)

                    Column {
                        id: invMeta
                        anchors { left: parent.left; right: invBtns.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Text {
                            width: parent.width
                            text: modelData.code
                            color: Theme.text
                            font { pixelSize: Theme.fontSize; weight: Font.DemiBold }
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }
                        Text {
                            width: parent.width
                            text: (modelData.maxUses > 0
                                   ? qsTr("%1 / %2 uses").arg(modelData.usedCount).arg(modelData.maxUses)
                                   : qsTr("%1 uses").arg(modelData.usedCount))
                                  + (modelData.expiresText ? " · " + qsTr("Expires %1").arg(modelData.expiresText) : "")
                            color: Theme.subtle
                            font.pixelSize: Theme.smallFont
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }
                    }

                    Row {
                        id: invBtns
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        spacing: 4
                        WIconButton {
                            objectName: "copyInviteCode-" + index
                            width: 34; height: 34
                            iconName: "copy"
                            hint: qsTr("Copy code")
                            onClicked: Cloud.copyToClipboard(modelData.code)
                        }
                        WIconButton {
                            objectName: "copyInviteLink-" + index
                            width: 34; height: 34
                            iconName: "link"
                            hint: qsTr("Copy invite link")
                            onClicked: Cloud.copyToClipboard(modelData.joinUrl)
                        }
                        WIconButton {
                            objectName: "revokeInvite-" + index
                            width: 34; height: 34
                            iconName: "trash"
                            iconColor: Theme.danger
                            hint: qsTr("Revoke invite")
                            onClicked: Cloud.revokeInvite(Cloud.currentGroup.id, modelData.code)
                        }
                    }
                }
            }
        }
    }

    buttons: [
        WButton {
            objectName: "inviteCloseBtn"
            text: qsTr("Done")
            onClicked: d.close()
        }
    ]
}
