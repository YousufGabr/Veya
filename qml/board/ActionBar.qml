import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

// Top right: undo, redo, background, export.
Panel {
    id: bar
    signal exportWanted()
    width: row.width + 8; height: 48
    Row {
        id: row
        x: 4; y: 4
        WIconButton { objectName: "undo"; visible: !Board.readOnly; iconName: "undo"; hint: qsTr("Undo"); shortcut: App.shortcut("undo"); enabled: Board.canUndo; onClicked: Board.run("undo") }
        WIconButton { objectName: "redo"; visible: !Board.readOnly; iconName: "redo"; hint: qsTr("Redo"); shortcut: App.shortcut("redo"); enabled: Board.canRedo; onClicked: Board.run("redo") }
        WIconButton {
            id: background
            objectName: "background"
            visible: !Board.readOnly
            iconName: "background"; hint: qsTr("Background")
            active: popup.visible
            onClicked: popup.toggle(background)
        }
        WIconButton { objectName: "export"; iconName: "export"; hint: qsTr("Export"); shortcut: App.shortcut("export"); onClicked: bar.exportWanted() }
    }
    WPopup {
        id: popup
        objectName: "backgroundPopup"
        above: false
        name: qsTr("Background")
        contentItem: BackgroundEditor { style: Board.style; onEdited: c => Board.setStyle(c) }
    }
}
