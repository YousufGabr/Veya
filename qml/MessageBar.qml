import QtQuick
import Whiteboard.Ui
import "components"

// Short messages at the bottom. A new one replaces the old one.
Rectangle {
    id: bar
    property bool blocksCanvas: true
    property string text
    property string action
    objectName: "message"
    visible: opacity > 0
    opacity: 0
    width: row.width + 28; height: Math.max(44, label.height + 20); radius: Math.min(height / 2, Theme.radius + 4)
    color: Theme.tip
    Behavior on opacity { NumberAnimation { duration: Theme.normal } }
    transform: Translate { y: (1 - bar.opacity) * 18 }     // rises and sinks again
    Accessible.role: Accessible.AlertMessage
    Accessible.name: text
    function hide() { opacity = 0; timer.stop() }
    Connections {
        target: App
        function onMessage(text, action) {
            bar.text = text; bar.action = action
            bar.opacity = 1
            timer.interval = action ? 7000 : Math.max(4000, text.length * 70)
            timer.restart()
        }
        function onScreenChanged() { if (App.screen === "board") bar.hide() }
    }
    Timer { id: timer; onTriggered: bar.opacity = 0 }
    Row {
        id: row
        x: 16; height: parent.height
        spacing: 10
        Text {
            id: label
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, bar.parent.width - 200)
            text: bar.text; color: "white"; font.pixelSize: Theme.fontSize; wrapMode: Text.Wrap; textFormat: Text.PlainText
            maximumLineCount: 4; elide: Text.ElideRight
        }
        WMenuRow {
            objectName: "messageAction"
            visible: bar.action
            anchors.verticalCenter: parent.verticalCenter
            width: act.implicitWidth + 20; height: 32
            Accessible.role: Accessible.Button
            Accessible.name: bar.action
            background: Rectangle { radius: height / 2; color: parent.hovered ? Theme.tipHover : "transparent"; border { width: parent.visualFocus ? 2 : 0; color: "white" } Behavior on color { ColorAnimation { duration: Theme.fast } } }
            onClicked: { bar.hide(); App.messageAction() }
            Text { id: act; anchors.centerIn: parent; text: bar.action; color: Theme.tipAccent; font { pixelSize: Theme.fontSize; weight: Font.DemiBold } }
        }
        WIconButton {
            anchors.verticalCenter: parent.verticalCenter
            width: 30; height: 30
            iconName: "close"; iconColor: "#c8ced6"; hint: qsTr("Close the message")
            background: Rectangle { radius: height / 2; color: parent.hovered ? Theme.tipHover : "transparent"; border { width: parent.visualFocus ? 2 : 0; color: "white" } }
            onClicked: bar.hide()
        }
    }
}
