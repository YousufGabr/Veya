import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

// Stays until saving works again.
Rectangle {
    id: bar
    property bool blocksCanvas: true
    property FilePicker files
    objectName: "saveFailure"
    visible: Board.saveState === "failing"
    height: Math.max(48, text.implicitHeight + 16); radius: Math.min(height / 2, Theme.radius + 4)
    color: Theme.danger
    Accessible.role: Accessible.AlertMessage
    Accessible.name: text.text
    Icon { id: icon; name: "warning"; color: Theme.dangerText; anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter } }
    Text {
        id: text
        anchors { left: icon.right; right: copy.left; margins: 12; verticalCenter: parent.verticalCenter }
        text: qsTr("Your changes cannot be saved right now. The app keeps trying.") + (Board.saveError ? " " + Board.saveError : "")
        color: Theme.dangerText; font.pixelSize: Theme.fontSize; wrapMode: Text.Wrap; textFormat: Text.PlainText
        maximumLineCount: 3; elide: Text.ElideRight
    }
    WButton {
        id: copy
        objectName: "saveCopy"
        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
        text: qsTr("Save a copy elsewhere…")
        onClicked: bar.files.saveFile(qsTr("Save a copy"), qsTr("Veya board (*.%1)").arg(App.extension), App.suggestedCopy(), App.extension, u => App.saveCopy(u[0]))
    }
}
