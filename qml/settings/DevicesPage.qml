import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

Column {
    id: page
    readonly property var modes: [{ value: "select", text: qsTr("Select") }, { value: "draw", text: qsTr("Draw") }, { value: "erase", text: qsTr("Erase") }, { value: "pan", text: qsTr("Move the view") }]
    readonly property var actions: [{ value: 0, text: qsTr("Lasso select while held") }, { value: 1, text: qsTr("Erase while held") }, { value: 2, text: qsTr("Move the view while held") }, { value: 3, text: qsTr("Undo") }, { value: 4, text: qsTr("Nothing") }]
    PageTitle { text: qsTr("Mouse and tablet") }
    SettingRow {
        title: qsTr("Mouse starts with")
        detail: qsTr("The tool of the mouse when a board opens.")
        WComboBox { objectName: "mouseTool"; name: qsTr("Mouse starts with"); model: page.modes; value: Prefs.mouseTool; onChosen: v => Prefs.mouseTool = v }
    }
    SettingRow {
        title: qsTr("Pen starts with")
        detail: qsTr("The tool of the tablet pen. The other end of the pen always erases.")
        WComboBox { objectName: "tabletTool"; name: qsTr("Pen starts with"); model: page.modes; value: Prefs.tabletTool; onChosen: v => Prefs.tabletTool = v }
    }
    SettingRow {
        title: qsTr("Tablet input")
        detail: qsTr("WinTab is better if your pen has two side buttons, because Windows Ink reports only one of them.")
        WComboBox { objectName: "tabletInput"; name: qsTr("Tablet input"); model: [{ value: 0, text: qsTr("Automatic") }, { value: 1, text: qsTr("Windows Ink") }, { value: 2, text: qsTr("WinTab") }]; value: Prefs.tabletInput; onChosen: v => Prefs.tabletInput = v }
    }
    SettingRow {
        title: qsTr("First pen button")
        WComboBox { objectName: "penButton1"; name: qsTr("First pen button"); model: page.actions; value: Prefs.penButton1; onChosen: v => Prefs.penButton1 = v }
    }
    SettingRow {
        title: qsTr("Second pen button")
        WComboBox { objectName: "penButton2"; name: qsTr("Second pen button"); model: page.actions; value: Prefs.penButton2; onChosen: v => Prefs.penButton2 = v }
    }
    Item { width: 1; height: 16 }
    Rectangle {
        id: test
        objectName: "buttonTest"
        property int seen: 0
        width: parent.width; height: 76; radius: Theme.radius
        color: seen ? Theme.accentSoft : Theme.page
        border { width: 1; color: seen ? Theme.accent : Theme.line }
        Accessible.role: Accessible.StaticText
        Accessible.name: message.text
        Icon { id: icon; x: 20; anchors.verticalCenter: parent.verticalCenter; name: "stylus"; size: 28; color: test.seen ? Theme.accent : Theme.subtle }
        WLabel {
            id: message
            anchors { left: icon.right; right: parent.right; margins: 16; verticalCenter: parent.verticalCenter }
            text: test.seen === 1 ? qsTr("First button received.") : test.seen === 2 ? qsTr("Second button received.")
                                  : qsTr("Hold the pen just above the tablet and press one of its buttons now, to see which one arrives.")
        }
        Connections { target: Events; function onPenButton(button) { test.seen = button; back.restart() } }
        Timer { id: back; interval: 4000; onTriggered: test.seen = 0 }
    }
}
