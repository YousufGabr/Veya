import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

Column {
    id: page
    PageTitle { text: qsTr("General") }
    SettingRow {
        title: qsTr("Appearance")
        detail: qsTr("Colors of the app itself. Boards keep their own background.")
        WSegments {
            objectName: "theme"
            width: 270
            name: qsTr("Appearance")
            options: [{ value: 0, text: qsTr("System") }, { value: 1, text: qsTr("Light") }, { value: 2, text: qsTr("Dark") }]
            value: Prefs.theme
            onChosen: v => Prefs.theme = v
        }
    }
    SettingRow {
        title: qsTr("Startup animation")
        detail: qsTr("Draws the logo when the app opens. A click or any key skips it.")
        WSwitch { objectName: "startupAnimation"; name: qsTr("Startup animation"); checked: Prefs.startupAnimation; onToggled: { Prefs.startupAnimation = checked; checked = Qt.binding(() => Prefs.startupAnimation) } }
    }
    SettingRow {
        title: qsTr("Folder for boards")
        detail: App.folder
        WButton { objectName: "changeFolder"; iconName: "folder"; text: qsTr("Change…"); enabled: App.folderProgress < 0; onClicked: files.chooseFolder(qsTr("Folder for boards"), v => page.ask(v[0])) }
    }
    Column {
        visible: App.folderProgress >= 0
        width: parent.width; topPadding: 10; spacing: 6
        WLabel { subtle: true; text: qsTr("Moving the boards…") }
        WProgress { width: parent.width; value: Math.max(0, App.folderProgress) }
    }
    SettingRow {
        title: qsTr("Line thickness when resizing")
        detail: qsTr("Which lines get thicker or thinner when you resize them.")
        WComboBox {
            objectName: "thicknessPolicy"
            name: qsTr("Line thickness when resizing")
            model: [{ value: 0, text: qsTr("Handwriting only") }, { value: 1, text: qsTr("Handwriting and shapes") }, { value: 2, text: qsTr("Never change") }]
            value: Prefs.thicknessPolicy
            onChosen: v => Prefs.thicknessPolicy = v
        }
    }
    SettingRow {
        title: qsTr("Scribble to erase")
        detail: qsTr("Scribble over something to delete it. One undo brings everything back.")
        WSwitch { objectName: "scribble"; name: qsTr("Scribble to erase"); checked: Prefs.scribbleToErase; onToggled: { Prefs.scribbleToErase = checked; checked = Qt.binding(() => Prefs.scribbleToErase) } }
    }
    SettingRow {
        title: qsTr("Scribble sensitivity")
        detail: qsTr("High: a few quick strokes are enough. Low: only a long, dense scribble erases, so writing and shading are safer.")
        enabled: Prefs.scribbleToErase
        opacity: enabled ? 1 : 0.45
        WSegments {
            objectName: "scribbleSensitivity"
            width: 270
            name: qsTr("Scribble sensitivity")
            options: [{ value: 0, text: qsTr("Low") }, { value: 1, text: qsTr("Normal") }, { value: 2, text: qsTr("High") }]
            value: Prefs.scribbleSensitivity
            onChosen: v => Prefs.scribbleSensitivity = v
        }
    }
    FilePicker { id: files }
    function ask(url) { dialog.folder = url; dialog.open() }
    WDialog {
        id: dialog
        objectName: "folderDialog"
        property url folder
        title: qsTr("Move your boards too?")
        WLabel { width: parent.width; text: qsTr("New boards will be kept in this folder:") }
        WLabel { width: parent.width; wrapMode: Text.WrapAnywhere; color: Theme.subtle; text: decodeURIComponent(String(dialog.folder).replace(/^file:(\/\/\/)?/, "")).replace(/\//g, "\\") }
        WLabel { width: parent.width; text: qsTr("You can move your present boards there as well. Boards left behind do not appear in the list until you choose the old folder again.") }
        buttons: [
            WButton { text: qsTr("Cancel"); onClicked: dialog.close() },
            WButton { objectName: "folderOnly"; text: qsTr("Do not move"); onClicked: { dialog.close(); App.setFolder(dialog.folder, false) } },
            WButton { objectName: "folderMove"; highlighted: true; text: qsTr("Move boards"); onClicked: { dialog.close(); App.setFolder(dialog.folder, true) } }
        ]
    }
}
