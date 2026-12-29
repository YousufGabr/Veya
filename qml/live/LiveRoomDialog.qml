import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Modal for joining a live room by code, managing your active hosted rooms, or creating a new live room.
WDialog {
    id: d
    objectName: "liveRoomDialog"
    property string mode: "join" // "join" | "create"
    property string seedBoardId: ""
    property string seedBoardTitle: ""
    property bool startReadOnly: true // default: Read-Only

    function openJoin() {
        mode = "join"
        seedBoardId = ""
        seedBoardTitle = ""
        codeField.text = ""
        Cloud.refreshActiveLiveRooms()
        open()
    }

    function openCreateEmpty() {
        mode = "create"
        seedBoardId = ""
        seedBoardTitle = ""
        titleField.text = ""
        startReadOnly = true
        Cloud.refreshActiveLiveRooms()
        open()
    }

    function openCreateFromBoard(boardId, boardTitle) {
        mode = "create"
        seedBoardId = boardId || ""
        seedBoardTitle = boardTitle || ""
        titleField.text = boardTitle || ""
        startReadOnly = true
        open()
    }

    title: mode === "create" ? qsTr("Create Live Room") : qsTr("Live Room")
    onOpened: {
        if (mode === "create") titleField.forceActiveFocus()
        else codeField.forceActiveFocus()
    }

    Connections {
        target: Cloud
        function onLiveRoomOpened() { if (d.opened) d.close() }
    }

    WSegments {
        objectName: "liveRoomMode"
        width: parent.width
        name: qsTr("Live Room mode")
        options: [
            { value: "join", text: qsTr("Join room") },
            { value: "create", text: qsTr("Create room") }
        ]
        value: d.mode
        onChosen: v => {
            d.mode = v
            if (v === "create") titleField.forceActiveFocus()
            else {
                Cloud.refreshActiveLiveRooms()
                codeField.forceActiveFocus()
            }
        }
    }

    // ---- Join Room + My Active Rooms ----
    Column {
        visible: d.mode === "join"
        width: parent.width
        spacing: 12

        Column {
            width: parent.width
            spacing: 6
            WLabel { width: parent.width; subtle: true; text: qsTr("Enter an 8-character room code to join a live whiteboard.") }
            WTextField {
                id: codeField
                objectName: "liveCodeField"
                width: parent.width
                iconName: "link"
                placeholderText: qsTr("e.g. ABCD-2345")
                maximumLength: 16
                Keys.onReturnPressed: if (text.trim().length > 0 && !Cloud.liveBusy) Cloud.joinLiveRoom(text)
                Keys.onEnterPressed: if (text.trim().length > 0 && !Cloud.liveBusy) Cloud.joinLiveRoom(text)
            }
        }

        // My Active Rooms section (from UserRooms DO)
        Column {
            width: parent.width
            spacing: 6
            visible: Cloud.activeLiveRoomsLoading || Cloud.activeLiveRooms.length > 0

            Rectangle { width: parent.width; height: 1; color: Theme.line }

            Row {
                width: parent.width
                spacing: 8
                WLabel {
                    text: qsTr("My Active Rooms")
                    font.weight: Font.DemiBold
                    anchors.verticalCenter: parent.verticalCenter
                }
                Spinner {
                    visible: Cloud.activeLiveRoomsLoading
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Repeater {
                model: Cloud.activeLiveRooms
                delegate: Rectangle {
                    required property var modelData
                    width: parent.width
                    height: 46
                    radius: Theme.smallRadius
                    color: Theme.surface
                    border { width: 1; color: Theme.line }

                    Row {
                        anchors { fill: parent; leftMargin: 10; rightMargin: 8 }
                        spacing: 6

                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - actionsRow.width - 6
                            spacing: 2
                            Text {
                                width: parent.width
                                text: modelData.title || qsTr("Live Room")
                                color: Theme.text
                                font { pixelSize: Theme.fontSize; weight: Font.Medium }
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                            Text {
                                text: modelData.code + (modelData.readOnly ? qsTr(" · View only") : qsTr(" · Editable"))
                                color: Theme.subtle
                                font.pixelSize: Theme.smallFont
                                textFormat: Text.PlainText
                            }
                        }

                        Row {
                            id: actionsRow
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4
                            WIconButton {
                                objectName: "copyActiveRoomCode_" + modelData.code
                                width: 30; height: 30
                                iconName: "copy"
                                hint: qsTr("Copy code")
                                onClicked: Cloud.copyToClipboard(modelData.code)
                            }
                            WButton {
                                objectName: "rejoinActiveRoom_" + modelData.code
                                height: 30
                                leftPadding: 10; rightPadding: 10
                                enabled: !Cloud.liveBusy
                                text: qsTr("Rejoin")
                                onClicked: Cloud.joinLiveRoom(modelData.code)
                            }
                            WIconButton {
                                objectName: "endActiveRoom_" + modelData.code
                                width: 30; height: 30
                                iconName: "trash"
                                iconColor: Theme.danger
                                hint: qsTr("End room")
                                onClicked: Cloud.endActiveLiveRoom(modelData.code)
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- Create Room ----
    Column {
        visible: d.mode === "create"
        width: parent.width
        spacing: 12

        Column {
            width: parent.width
            spacing: 6
            WLabel { width: parent.width; subtle: true; text: qsTr("Room title") }
            WTextField {
                id: titleField
                objectName: "liveTitleField"
                width: parent.width
                placeholderText: qsTr("Live Room")
                maximumLength: 120
                Keys.onReturnPressed: if (!Cloud.liveBusy) Cloud.createLiveRoom(d.seedBoardId, titleField.text, d.startReadOnly)
                Keys.onEnterPressed: if (!Cloud.liveBusy) Cloud.createLiveRoom(d.seedBoardId, titleField.text, d.startReadOnly)
            }
        }

        // Source notice when starting from a local board vs empty board
        Rectangle {
            width: parent.width
            height: sourceRow.implicitHeight + 16
            radius: Theme.smallRadius
            color: Theme.surface
            border { width: 1; color: Theme.line }

            Row {
                id: sourceRow
                anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 10 }
                spacing: 8
                Icon { name: "board"; size: 16; color: Theme.subtle; anchors.verticalCenter: parent.verticalCenter }
                WLabel {
                    width: parent.width - 24 - (clearSeedBtn.visible ? clearSeedBtn.width + 8 : 0)
                    subtle: true
                    text: d.seedBoardId.length > 0
                          ? qsTr("Starts with a snapshot of “%1” (your local board is not modified).").arg(d.seedBoardTitle || qsTr("Board"))
                          : qsTr("Starts with an empty board using your default background.")
                    anchors.verticalCenter: parent.verticalCenter
                }
                WButton {
                    id: clearSeedBtn
                    visible: d.seedBoardId.length > 0
                    height: 28
                    leftPadding: 8; rightPadding: 8
                    text: qsTr("Use empty")
                    onClicked: { d.seedBoardId = ""; d.seedBoardTitle = "" }
                }
            }
        }

        // Read-Only toggle (ON by default)
        Item {
            width: parent.width
            height: Math.max(roLabelCol.implicitHeight, roSwitch.implicitHeight)
            Column {
                id: roLabelCol
                anchors { left: parent.left; right: roSwitch.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                spacing: 2
                WLabel { width: parent.width; text: qsTr("View-only by default") }
                WLabel { width: parent.width; subtle: true; text: qsTr("Only you can draw until you enable editing for everyone.") }
            }
            WSwitch {
                id: roSwitch
                objectName: "liveReadOnlySwitch"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                name: qsTr("View-only by default")
                checked: d.startReadOnly
                onToggled: d.startReadOnly = checked
            }
        }
    }

    buttons: [
        WButton {
            objectName: "liveDialogCancel"
            text: qsTr("Cancel")
            onClicked: d.close()
        },
        WButton {
            objectName: "confirmJoinLive"
            visible: d.mode === "join"
            highlighted: true
            busy: Cloud.liveBusy
            enabled: codeField.text.trim().length > 0 && !Cloud.liveBusy
            text: qsTr("Join room")
            onClicked: Cloud.joinLiveRoom(codeField.text)
        },
        WButton {
            objectName: "confirmCreateLive"
            visible: d.mode === "create"
            highlighted: true
            busy: Cloud.liveBusy
            enabled: !Cloud.liveBusy
            text: qsTr("Create & Open")
            onClicked: Cloud.createLiveRoom(d.seedBoardId, titleField.text, d.startReadOnly)
        }
    ]
}
