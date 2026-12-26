import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Dialog to create a new private group or join one with an invite code.
WDialog {
    id: d
    objectName: "createJoinGroupDialog"
    property string mode: "create" // "create" | "join"

    function openCreate() {
        mode = "create"
        nameField.text = ""
        open()
    }
    function openJoin() {
        mode = "join"
        codeField.text = ""
        open()
    }

    title: mode === "create" ? qsTr("Create a group") : qsTr("Join a group")
    onOpened: {
        if (mode === "create") nameField.forceActiveFocus()
        else codeField.forceActiveFocus()
    }

    Connections {
        target: Cloud
        function onGroupCreated() { if (d.opened && d.mode === "create") d.close() }
        function onGroupJoined() { if (d.opened && d.mode === "join") d.close() }
    }

    WSegments {
        objectName: "createJoinMode"
        width: parent.width
        name: qsTr("Action")
        options: [
            { value: "create", text: qsTr("Create group") },
            { value: "join", text: qsTr("Join with code") }
        ]
        value: d.mode
        onChosen: v => {
            d.mode = v
            if (v === "create") nameField.forceActiveFocus()
            else codeField.forceActiveFocus()
        }
    }

    Column {
        visible: d.mode === "create"
        width: parent.width
        spacing: 8
        WLabel { width: parent.width; subtle: true; text: qsTr("Groups are private and invite-only. You can invite up to 100 members.") }
        WTextField {
            id: nameField
            objectName: "groupNameField"
            width: parent.width
            placeholderText: qsTr("Group name (e.g. Design Team)")
            maximumLength: 80
            Keys.onReturnPressed: if (text.trim().length > 0 && !Cloud.busy) Cloud.createGroup(text)
            Keys.onEnterPressed: if (text.trim().length > 0 && !Cloud.busy) Cloud.createGroup(text)
        }
    }

    Column {
        visible: d.mode === "join"
        width: parent.width
        spacing: 8
        WLabel { width: parent.width; subtle: true; text: qsTr("Enter an invite code or paste a whiteboard://join/ link.") }
        WTextField {
            id: codeField
            objectName: "inviteCodeField"
            width: parent.width
            iconName: "link"
            placeholderText: qsTr("e.g. K9P4-M7QX")
            maximumLength: 160
            Keys.onReturnPressed: if (text.trim().length > 0 && !Cloud.busy) Cloud.joinByInvite(text)
            Keys.onEnterPressed: if (text.trim().length > 0 && !Cloud.busy) Cloud.joinByInvite(text)
        }
    }

    buttons: [
        WButton {
            objectName: "createJoinCancel"
            text: qsTr("Cancel")
            onClicked: d.close()
        },
        WButton {
            objectName: "confirmCreateGroup"
            visible: d.mode === "create"
            highlighted: true
            busy: Cloud.busy
            enabled: nameField.text.trim().length > 0 && !Cloud.busy
            text: qsTr("Create group")
            onClicked: Cloud.createGroup(nameField.text)
        },
        WButton {
            objectName: "confirmJoinGroup"
            visible: d.mode === "join"
            highlighted: true
            busy: Cloud.busy
            enabled: codeField.text.trim().length > 0 && !Cloud.busy
            text: qsTr("Join group")
            onClicked: Cloud.joinByInvite(codeField.text)
        }
    ]
}
