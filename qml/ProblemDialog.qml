import QtQuick
import Whiteboard.Ui
import "components"

// Problems when opening, creating or closing a board.
WDialog {
    id: d
    property string kind
    property string detail
    property string boardId
    property string backup
    property FilePicker files
    objectName: "problemDialog"
    title: kind === "damaged" ? qsTr("This board is damaged") : kind === "inUse" ? qsTr("This board is already open")
         : kind === "notSaved" ? qsTr("Not everything could be saved") : qsTr("That did not work")
    Connections {
        target: App
        function onProblem(kind, text, id, backup) { d.kind = kind; d.detail = text; d.boardId = id; d.backup = backup; d.open() }
    }
    WLabel { width: parent.width; visible: text; text: d.detail }
    WLabel {
        width: parent.width; visible: text
        text: d.kind === "inUse" ? qsTr("Close it in the other window first, then try again.")
            : d.kind === "damaged" ? (d.backup ? qsTr("There is a backup: %1. The damaged file is kept beside it.").arg(d.backup) : qsTr("There is no backup of it. The damaged file is left as it is."))
            : d.kind === "notSaved" ? qsTr("If you leave now, your latest changes to this board are lost.") : ""
    }
    buttons: [
        WButton { objectName: "problemCopy"; visible: d.kind === "notSaved"; text: qsTr("Save a copy…"); onClicked: d.files.saveFile(qsTr("Save a copy"), qsTr("Veya board (*.%1)").arg(App.extension), App.suggestedCopy(), App.extension, u => App.saveCopy(u[0])) },
        WButton { objectName: "problemLeave"; visible: d.kind === "notSaved"; danger: true; text: qsTr("Leave anyway"); onClicked: { d.close(); App.leaveAnyway() } },
        WButton { objectName: "problemClose"; highlighted: !restore.visible; text: d.kind === "notSaved" ? qsTr("Stay") : d.backup ? qsTr("Cancel") : qsTr("Close"); onClicked: d.close() },
        WButton { id: restore; objectName: "problemRestore"; visible: d.kind === "damaged" && d.backup; highlighted: true; text: qsTr("Restore the backup"); onClicked: { d.close(); App.restoreBackup(d.boardId) } }
    ]
}
