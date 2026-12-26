import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

// Top right: undo, redo, presets, background, export.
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
            id: presets
            objectName: "boardPresets"
            visible: !Board.readOnly
            iconName: "star"; hint: qsTr("Presets")
            active: presetPopup.visible
            onClicked: presetPopup.toggle(presets)
        }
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
        id: presetPopup
        objectName: "boardPresetPopup"
        above: false
        name: qsTr("Presets")
        padding: 10
        contentWidth: 270
        onAboutToShow: { backgroundChoice.reveal(); penChoice.reveal() }
        contentItem: Column {
            spacing: 10
            PresetChoice { id: backgroundChoice; prefix: "boardBackground"; title: qsTr("Background"); presets: Prefs.backgroundPresets; chosen: App.boardBackground; onPicked: i => App.useBackgroundPreset(i) }
            Rectangle { width: parent.width; height: 1; color: Theme.line }
            PresetChoice { id: penChoice; prefix: "boardPens"; title: qsTr("Pens"); presets: Prefs.penPresets; chosen: App.boardPens; onPicked: i => App.usePenPreset(i) }
            WLabel { x: 4; width: parent.width - 8; subtle: true; text: qsTr("Add or change presets in Settings.") }
        }
    }
    WPopup {
        id: popup
        objectName: "backgroundPopup"
        above: false
        name: qsTr("Background")
        contentItem: BackgroundEditor { style: Board.style; onEdited: c => Board.setStyle(c) }
    }
}
