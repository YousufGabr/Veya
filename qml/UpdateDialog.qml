import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import "components"

WDialog {
    id: d
    objectName: "updateDialog"
    title: Updates.downloading
           ? qsTr("Updating %1…").arg(App.name)
           : qsTr("Update available")
    width: Math.min(480, parent ? parent.width - 32 : 480)
    closePolicy: Updates.downloading ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape

    Connections {
        target: Updates
        function onDialogOpenChanged() {
            if (Updates.dialogOpen && !d.visible) d.open()
            else if (!Updates.dialogOpen && d.visible) d.close()
        }
    }
    onClosed: Updates.dialogOpen = false

    WLabel {
        width: parent.width
        font.weight: Font.DemiBold
        text: qsTr("%1 %2 is available (you have %3).").arg(App.name).arg(Updates.latestVersion).arg(Updates.currentVersion)
    }

    WLabel {
        visible: Updates.installerSizeText.length > 0 && !Updates.downloading
        subtle: true
        width: parent.width
        text: qsTr("Download size: %1").arg(Updates.installerSizeText)
    }

    Rectangle {
        visible: Updates.releaseNotes.length > 0 && !Updates.downloading
        width: parent.width
        height: Math.min(180, notesText.implicitHeight + 24)
        radius: Theme.smallRadius
        color: Theme.page
        border { width: 1; color: Theme.line }

        Flickable {
            id: notesFlick
            anchors { fill: parent; margins: 12 }
            clip: true
            contentHeight: notesText.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height

            WLabel {
                id: notesText
                width: notesFlick.width
                font.pixelSize: Theme.smallFont
                text: Updates.releaseNotes
            }
        }
    }

    Column {
        visible: Updates.downloading
        width: parent.width
        spacing: 8

        Rectangle {
            width: parent.width
            height: 8
            radius: 4
            color: Theme.hover
            clip: true

            Rectangle {
                height: parent.height
                radius: 4
                width: Updates.state === "downloading"
                       ? Math.max(0, Math.min(parent.width, parent.width * Updates.downloadProgress))
                       : parent.width
                color: Theme.accent
                Behavior on width { NumberAnimation { duration: Theme.fast } }
            }
        }

        WLabel {
            subtle: true
            width: parent.width
            text: Updates.state === "verifying"
                  ? qsTr("Verifying download…")
                  : Updates.state === "installing"
                    ? qsTr("Starting installer and restarting %1…").arg(App.name)
                    : qsTr("Downloading update… %1%").arg(Math.round(Updates.downloadProgress * 100))
        }
    }

    WLabel {
        visible: Updates.state === "error" && Updates.errorText.length > 0
        width: parent.width
        color: Theme.danger
        text: Updates.errorText
    }

    buttons: [
        WButton {
            objectName: "updateSkip"
            visible: !Updates.downloading
            text: qsTr("Skip version")
            onClicked: Updates.skipVersion()
        },
        WButton {
            objectName: "updateLater"
            visible: !Updates.downloading
            text: qsTr("Later")
            onClicked: Updates.remindLater()
        },
        WButton {
            objectName: "updateNow"
            visible: !Updates.downloading
            highlighted: true
            text: Updates.state === "error" ? qsTr("Try again") : qsTr("Update now")
            onClicked: Updates.startDownload()
        },
        WButton {
            objectName: "updateCancel"
            visible: Updates.downloading && Updates.state !== "installing"
            text: qsTr("Cancel")
            onClicked: Updates.cancelDownload()
        }
    ]
}
