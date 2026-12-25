import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

// Top left: back, title, save state.
Panel {
    id: bar
    property real available: 400
    property bool editing: false
    width: row.width + 12; height: 48
    function edit() { if (Board.readOnly) return; editing = true; field.text = Board.title; field.forceActiveFocus(); field.selectAll() }
    function finish(keep) { if (!editing) return; editing = false; if (keep) Board.rename(field.text) }
    Row {
        id: row
        x: 4; height: parent.height
        spacing: 2
        WIconButton { objectName: "back"; iconName: "back"; hint: qsTr("All boards"); anchors.verticalCenter: parent.verticalCenter; onClicked: { bar.finish(true); App.showHome() } }
        WMenuRow {
            id: title
            objectName: "title"
            visible: !bar.editing
            width: Math.min(measure.implicitWidth + 24, bar.available - 160); height: 36
            anchors.verticalCenter: parent.verticalCenter
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Rename the board: %1").arg(Board.title)
            onClicked: bar.edit()
            Text { id: measure; visible: false; text: Board.title; font { pixelSize: 15; weight: Font.DemiBold } }
            Text {
                anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
                text: Board.title; font: measure.font; color: Theme.text
                elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; textFormat: Text.PlainText
            }
        }
        WTextField {
            id: field
            objectName: "titleField"
            visible: bar.editing
            width: Math.min(260, bar.available - 160)
            anchors.verticalCenter: parent.verticalCenter
            name: qsTr("Title")
            maximumLength: 120
            onAccepted: bar.finish(true)
            onActiveFocusChanged: if (!activeFocus) bar.finish(true)
            Keys.onEscapePressed: bar.finish(false)
        }
        Row {
            objectName: "saveState"
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 6; rightPadding: 8
            spacing: 5
            Icon {
                size: 15
                name: Board.readOnly ? "info" : Board.saveState === "saved" ? "check" : Board.saveState === "failing" ? "warning" : "more"
                color: Board.saveState === "failing" ? Theme.danger : Theme.subtle
                anchors.verticalCenter: parent.verticalCenter
            }
            WLabel {
                subtle: true
                width: Math.max(implicitWidth, 48)
                color: Board.saveState === "failing" ? Theme.danger : Theme.subtle
                text: Board.readOnly ? qsTr("View only") : Board.saveState === "saved" ? qsTr("Saved") : Board.saveState === "failing" ? qsTr("Not saved") : qsTr("Saving…")
            }
        }
    }
}
