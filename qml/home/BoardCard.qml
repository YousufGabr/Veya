import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

T.AbstractButton {
    id: card
    required property int index
    required property string boardId
    required property string title
    required property string modified
    required property string thumbnail
    required property bool readOnly
    property bool renaming: false
    property bool selected: false
    property Item list: null
    signal menu(Item from)
    function rename() { renaming = true; field.text = title; field.forceActiveFocus(); field.selectAll() }
    function finish(keep) {
        if (!renaming) return
        renaming = false
        if (keep && field.text !== title) App.renameBoard(boardId, field.text)
        if (field.activeFocus && list) list.forceActiveFocus()
    }
    objectName: "card"
    hoverEnabled: true
    focusPolicy: Qt.NoFocus              // the grid has the focus
    Accessible.role: Accessible.ListItem
    Accessible.name: qsTr("%2, %1").arg(modified).arg(title)
    onClicked: App.openBoard(boardId)
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: card.menu(dots) }
    background: Rectangle {
        radius: Theme.radius
        color: Theme.surface
        border { width: card.selected ? 2 : 1; color: card.selected || card.hovered ? Theme.accent : Theme.line }
        Behavior on border.color { ColorAnimation { duration: Theme.fast } }
    }
    contentItem: Item {
        Item {
            id: thumb
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
            height: parent.height - 68
            Rectangle { anchors.fill: parent; radius: Theme.smallRadius; color: Theme.page }
            Icon { anchors.centerIn: parent; visible: image.status !== Image.Ready; name: "board"; size: 40; color: Theme.faint }
            Image { id: image; anchors.fill: parent; source: card.thumbnail; asynchronous: true; fillMode: Image.PreserveAspectFit; smooth: true; mipmap: true }
        }
        Text {
            visible: !card.renaming
            anchors { left: parent.left; right: dots.left; top: thumb.bottom; leftMargin: 14; topMargin: 9; rightMargin: 4 }
            text: card.title; elide: Text.ElideRight; color: Theme.text; textFormat: Text.PlainText
            font { pixelSize: Theme.fontSize; weight: Font.DemiBold }
        }
        WTextField {
            id: field
            objectName: "renameField"
            visible: card.renaming
            anchors { left: parent.left; right: dots.left; top: thumb.bottom; leftMargin: 8; topMargin: 2; rightMargin: 4 }
            height: 30; leftPadding: 6
            name: qsTr("New title")
            maximumLength: 120
            Keys.onReturnPressed: card.finish(true)       // not passed on: the grid would open the board
            Keys.onEnterPressed: card.finish(true)
            onActiveFocusChanged: if (!activeFocus) card.finish(true)
            Keys.onEscapePressed: card.finish(false)
        }
        WLabel {
            subtle: true
            anchors { left: parent.left; bottom: parent.bottom; leftMargin: 14; bottomMargin: 11 }
            text: card.readOnly ? qsTr("%1 · view only").arg(card.modified) : card.modified
        }
        WIconButton {
            id: dots
            objectName: "cardMenu"
            width: 34; height: 34
            anchors { right: parent.right; bottom: parent.bottom; margins: 12 }
            iconName: "more"; hint: qsTr("Rename or delete")
            focusPolicy: Qt.NoFocus
            onClicked: card.menu(dots)
        }
    }
}
