import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Multi-group checklist when updating a board that is shared to 2+ groups.
WDialog {
    id: d
    objectName: "updateSharedDialog"
    width: Math.min(460, parent ? parent.width - 32 : 460)
    title: qsTr("Update shared version")

    property string boardId: ""
    property var links: []
    property var checkedMap: ({})       // copies with nothing new cannot be chosen
    property string errorText: ""

    function openForBoard(bid, boardLinks) {
        boardId = bid
        links = boardLinks || []
        const m = {}
        for (let i = 0; i < links.length; ++i) m[links[i].groupId] = links[i].hasLocalChanges
        checkedMap = m
        errorText = ""
        open()
    }

    function selectedGroupIds() {
        const out = []
        for (let i = 0; i < links.length; ++i) {
            if (checkedMap[links[i].groupId]) out.push(links[i].groupId)
        }
        return out
    }

    function toggle(gid) {
        const next = Object.assign({}, checkedMap)
        next[gid] = !next[gid]
        checkedMap = next
    }

    Connections {
        target: Cloud
        function onShareFinished(ok) {
            if (!d.opened) return
            if (ok) d.close()
            else d.errorText = Cloud.lastError || qsTr("Update failed. Please try again.")
        }
    }

    Column {
        visible: !Cloud.transferActive
        width: parent.width
        spacing: 8

        WLabel {
            width: parent.width
            subtle: true
            text: qsTr("Choose which shared copies to update with your latest changes:")
        }

        Repeater {
            model: d.links
            T.AbstractButton {
                id: row
                required property var modelData
                required property int index
                readonly property bool isChecked: Boolean(d.checkedMap[modelData.groupId])
                objectName: "updateGroupCheck-" + index
                enabled: modelData.hasLocalChanges
                width: parent.width
                height: 44
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.CheckBox
                Accessible.name: modelData.groupName
                Accessible.checkable: true
                Accessible.checked: isChecked
                onClicked: d.toggle(modelData.groupId)

                background: Rectangle {
                    radius: Theme.smallRadius
                    color: row.isChecked ? Theme.accentSoft : row.hovered ? Theme.hover : Theme.page
                    border { width: 1; color: row.isChecked ? Theme.accent : Theme.line }
                    FocusRing { visible: row.visualFocus }
                }
                contentItem: Item {
                    Rectangle {
                        id: box
                        width: 20; height: 20; radius: 5
                        anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                        color: row.isChecked ? Theme.accent : Theme.surface
                        border { width: row.isChecked ? 0 : 1; color: Theme.fieldLine }
                        Icon { visible: row.isChecked; anchors.centerIn: parent; name: "check"; size: 14; color: Theme.accentText }
                    }
                    Text {
                        anchors { left: box.right; leftMargin: 10; right: ver.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: modelData.groupName
                        color: row.enabled ? Theme.text : Theme.disabled
                        font { pixelSize: Theme.fontSize; weight: Font.DemiBold }
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                    Text {
                        id: ver
                        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        text: modelData.hasLocalChanges ? qsTr("v%1 · updated locally").arg(modelData.version) : qsTr("v%1 · up to date").arg(modelData.version)
                        color: modelData.hasLocalChanges ? Theme.accent : Theme.subtle
                        font.pixelSize: Theme.smallFont
                        textFormat: Text.PlainText
                    }
                }
            }
        }
    }

    Column {
        visible: Cloud.transferActive
        width: parent.width
        spacing: 10
        WLabel { width: parent.width; text: Cloud.transferLabel || qsTr("Updating…") }
        Rectangle {
            width: parent.width; height: 6; radius: 3; color: Theme.line
            Accessible.role: Accessible.ProgressBar
            Accessible.name: qsTr("Upload progress: %1%").arg(Math.round(Cloud.transferProgress * 100))
            Rectangle { width: parent.width * Cloud.transferProgress; height: 6; radius: 3; color: Theme.accent }
        }
    }

    WLabel {
        objectName: "updateSharedErrorText"
        visible: !Cloud.transferActive && d.errorText.length > 0
        width: parent.width
        color: Theme.danger
        text: d.errorText
    }

    buttons: [
        WButton {
            objectName: "cancelUpdateShared"
            text: qsTr("Cancel")
            onClicked: {
                if (Cloud.transferActive) Cloud.cancelTransfer()
                d.close()
            }
        },
        WButton {
            objectName: "confirmUpdateShared"
            highlighted: true
            iconName: "upload"
            busy: Cloud.transferActive
            text: busy ? qsTr("Updating…") : qsTr("Update selected")
            enabled: !Cloud.transferActive && d.selectedGroupIds().length > 0
            onClicked: {
                d.errorText = ""
                Cloud.updateSharedBoards(d.boardId, d.selectedGroupIds())
            }
        }
    ]
}
