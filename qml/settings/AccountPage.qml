import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

Column {
    id: page
    objectName: "accountPage"
    spacing: 4

    Component.onCompleted: {
        if (Cloud.signedIn) {
            nameField.text = Cloud.user.displayName || ""
            Cloud.refreshProfile()
        }
    }

    Connections {
        target: Cloud
        function onAuthChanged() {
            if (Cloud.signedIn) nameField.text = Cloud.user.displayName || ""
        }
    }

    PageTitle { text: qsTr("Account") }

    // Not configured
    WLabel {
        visible: !Cloud.configured
        width: parent.width
        subtle: true
        text: qsTr("Online features are not configured in this build. Local boards work completely offline.")
    }

    // Signed out
    SettingRow {
        visible: Cloud.configured && !Cloud.signedIn
        title: qsTr("Sign in")
        detail: qsTr("Sign in to create private groups, share whiteboards, and sync updates. Local boards always stay on your computer.")
        WButton {
            objectName: "accountSignIn"
            highlighted: true
            iconName: "user"
            busy: Cloud.signingIn
            text: Cloud.signingIn ? qsTr("Cancel sign in") : qsTr("Sign in")
            onClicked: Cloud.signingIn ? Cloud.cancelSignIn() : Cloud.signIn()
        }
    }

    // Signed in profile header
    Rectangle {
        visible: Cloud.configured && Cloud.signedIn
        width: parent.width
        height: 76
        radius: Theme.radius
        color: Theme.page
        border { width: 1; color: Theme.line }

        Row {
            anchors { fill: parent; leftMargin: 16; rightMargin: 16 }
            spacing: 14

            Rectangle {
                width: 44; height: 44; radius: 22
                color: Theme.accentSoft
                anchors.verticalCenter: parent.verticalCenter
                Icon {
                    anchors.centerIn: parent
                    visible: !(Cloud.user.displayName || "").length
                    name: "user"
                    size: 22
                    color: Theme.accent
                }
                Text {
                    anchors.centerIn: parent
                    visible: (Cloud.user.displayName || "").length > 0
                    text: Cloud.initials(Cloud.user.displayName || "")
                    color: Theme.accent
                    font { pixelSize: 16; weight: Font.DemiBold }
                    textFormat: Text.PlainText
                }
            }

            Column {
                width: parent.width - 58
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    text: Cloud.user.displayName || ""
                    color: Theme.text
                    font { pixelSize: Theme.titleFont - 2; weight: Font.DemiBold }
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                Text {
                    width: parent.width
                    text: Cloud.user.email || ""
                    color: Theme.subtle
                    font.pixelSize: Theme.smallFont
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
        }
    }

    SettingRow {
        visible: Cloud.configured && Cloud.signedIn
        title: qsTr("Display name")
        detail: qsTr("Shown to members of groups you share boards with.")
        Row {
            spacing: Theme.gap
            WTextField {
                id: nameField
                objectName: "accountDisplayName"
                width: 190
                name: qsTr("Display name")
                maximumLength: 80
                onAccepted: if (text.trim().length > 0) Cloud.updateDisplayName(text)
            }
            WButton {
                objectName: "accountSaveName"
                busy: Cloud.busy
                text: qsTr("Save")
                enabled: nameField.text.trim().length > 0 && nameField.text.trim() !== (Cloud.user.displayName || "") && !Cloud.busy
                onClicked: Cloud.updateDisplayName(nameField.text)
            }
        }
    }

    SettingRow {
        id: storageRow
        visible: Cloud.configured && Cloud.signedIn
        readonly property real used: Cloud.user.storageUsedBytes ?? 0
        readonly property real limit: Math.max(1, Cloud.user.storageLimitBytes ?? 1)
        readonly property real ratio: Math.min(1, used / limit)
        title: qsTr("Cloud storage")
        detail: qsTr("%1 of %2 used · Up to %3 per shared board")
                .arg(Cloud.formatBytes(Cloud.user.storageUsedBytes ?? 0))
                .arg(Cloud.formatBytes(Cloud.user.storageLimitBytes ?? 0))
                .arg(Cloud.formatBytes(Cloud.user.maxBoardBytes ?? 0))
        Rectangle {
            width: 180; height: 8; radius: 4
            color: Theme.line
            Rectangle {
                width: Math.round(parent.width * storageRow.ratio)
                height: 8; radius: 4
                color: storageRow.ratio > 0.9 ? Theme.danger : Theme.accent
            }
        }
    }

    SettingRow {
        visible: Cloud.configured && Cloud.signedIn
        title: qsTr("Sign out")
        detail: qsTr("Sign out on this computer. Your local boards are not affected.")
        WButton {
            objectName: "accountSignOut"
            text: qsTr("Sign out")
            onClicked: Cloud.signOut()
        }
    }

    SettingRow {
        visible: Cloud.configured && Cloud.signedIn
        title: qsTr("Delete account")
        detail: qsTr("Permanently remove your online account, owned groups, shared boards, and likes.")
        WButton {
            objectName: "accountDeleteBtn"
            danger: true
            text: qsTr("Delete account…")
            onClicked: deleteAccountDialog.open()
        }
    }

    WDialog {
        id: deleteAccountDialog
        objectName: "deleteAccountDialog"
        title: qsTr("Delete your account?")
        WLabel {
            width: parent.width
            text: qsTr("This permanently deletes your cloud profile, all groups you own, your shared boards, and your likes. Local boards saved on this computer are not touched.")
        }
        buttons: [
            WButton { text: qsTr("Cancel"); onClicked: deleteAccountDialog.close() },
            WButton {
                objectName: "confirmDeleteAccount"
                danger: true
                text: qsTr("Delete account")
                onClicked: {
                    deleteAccountDialog.close()
                    Cloud.deleteAccount()
                }
            }
        ]
    }
}
