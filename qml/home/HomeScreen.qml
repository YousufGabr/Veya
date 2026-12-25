import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

FocusScope {
    id: home
    readonly property bool narrow: width < 860
    Rectangle { anchors.fill: parent; color: Theme.page; property bool blocksCanvas: true }

    Item {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 32; rightMargin: 32; topMargin: 24 }
        height: 40
        Text {
            id: name
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            text: App.name; color: Theme.text
            font { pixelSize: Theme.pageFont; weight: Font.DemiBold }
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.gap
            WTextField {
                id: search
                objectName: "search"
                width: home.narrow ? 170 : 240
                iconName: "search"
                placeholderText: qsTr("Search boards")
                onTextChanged: App.boards.search = text
                Keys.onEscapePressed: { text = ""; grid.forceActiveFocus() }
                Keys.onDownPressed: grid.forceActiveFocus()
            }
            WButton {
                objectName: "sort"
                iconName: "sort"
                text: App.boards.byName ? qsTr("By name") : qsTr("By date")
                Accessible.name: qsTr("Sorted %1. Press to change").arg(text)
                onClicked: App.boards.byName = !App.boards.byName
            }
            Row {
                spacing: 1
                WButton { objectName: "newBoard"; highlighted: true; iconName: "plus"; text: qsTr("New board"); hint: Prefs.presets.length > 1 ? qsTr("With the default preset") : ""; onClicked: App.createBoard() }
                WButton {
                    id: choose
                    objectName: "choosePreset"
                    highlighted: true; width: 34; leftPadding: 8; rightPadding: 8
                    Accessible.name: qsTr("New board from a preset")
                    hint: qsTr("Choose a preset")
                    onClicked: presetMenu.toggle(choose)
                    Icon { anchors.centerIn: parent; name: "chevron-down"; size: 18; color: Theme.accentText }
                }
            }
            WIconButton { objectName: "settings"; iconName: "settings"; hint: qsTr("Settings"); height: Theme.field; onClicked: App.showSettings() }
        }
    }

    GridView {
        id: grid
        objectName: "boards"
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom; leftMargin: 24; rightMargin: 24; topMargin: 20 }
        readonly property int columns: Math.max(1, Math.floor(width / 260))
        cellWidth: Math.floor(width / columns)
        cellHeight: Math.round((cellWidth - 32) * 0.625) + 84
        clip: true
        focus: true
        activeFocusOnTab: true
        boundsBehavior: Flickable.StopAtBounds
        model: App.boards
        keyNavigationEnabled: true
        reuseItems: false
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Boards")
        delegate: Item {
            id: cell
            required property int index
            required property string boardId
            required property string title
            required property string modified
            required property string thumbnail
            required property bool readOnly
            property alias card: inner
            width: grid.cellWidth; height: grid.cellHeight
            BoardCard {
                id: inner
                anchors { fill: parent; margins: 8 }
                index: cell.index; boardId: cell.boardId; title: cell.title; modified: cell.modified
                thumbnail: cell.thumbnail; readOnly: cell.readOnly
                selected: cell.GridView.isCurrentItem && grid.activeFocus
                list: grid
                onMenu: from => { grid.currentIndex = cell.index; cardMenu.card = inner; cardMenu.toggle(from) }
            }
        }
        Keys.onPressed: e => {
            const card = currentItem ? currentItem.card : null
            if (!card || card.renaming) return
            if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) App.openBoard(card.boardId)
            else if (e.key === Qt.Key_F2) card.rename()
            else if (e.key === Qt.Key_Delete) deleteDialog.ask(card)
            else if (e.key === Qt.Key_Menu) card.menu(card)
            else return
            e.accepted = true
        }
        // No fading in: a card that is moved meanwhile would stay pale.
        displaced: Transition { NumberAnimation { properties: "x,y"; duration: Theme.normal; easing.type: Easing.OutCubic } }
        WScrollBar {
            orientation: Qt.Vertical
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            parent: grid
            size: grid.visibleArea.heightRatio
            position: grid.visibleArea.yPosition
            onPositionChanged: if (pressed) grid.contentY = position * grid.contentHeight + grid.originY
        }
    }

    Column {
        objectName: "empty"
        visible: App.boards.count === 0
        anchors.centerIn: grid
        width: Math.min(420, grid.width)
        spacing: 14
        Icon { anchors.horizontalCenter: parent.horizontalCenter; name: App.boards.total ? "search" : "board"; size: 72; color: Theme.faint }
        WLabel {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            font { pixelSize: Theme.titleFont; weight: Font.DemiBold }
            text: App.boards.total ? qsTr("No board with this name") : qsTr("Your first board is one click away")
        }
        WLabel {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            color: Theme.subtle
            text: App.boards.total ? qsTr("Try fewer letters.") : qsTr("Draw, write and collect ideas on an endless page. Everything is saved by itself, on this computer.")
        }
        WButton {
            objectName: "firstBoard"
            visible: !App.boards.total
            anchors.horizontalCenter: parent.horizontalCenter
            highlighted: true; iconName: "plus"; text: qsTr("New board")
            onClicked: App.createBoard()
        }
    }

    WPopup {
        id: presetMenu
        objectName: "presetMenu"
        exclusive: true; above: false
        name: qsTr("New board from a preset")
        padding: 6
        contentWidth: 250
        contentItem: Column {
            Repeater {
                model: Prefs.presets
                WMenuRow {
                    required property var modelData
                    required property int index
                    objectName: "preset-" + index
                    text: modelData.name
                    detail: modelData.isDefault ? qsTr("Default") : ""
                    onClicked: { presetMenu.close(); App.createBoard(index) }
                }
            }
        }
    }
    WPopup {
        id: cardMenu
        objectName: "cardMenuPopup"
        property var card: null
        exclusive: true
        name: qsTr("Board")
        padding: 6
        contentWidth: 230
        contentItem: Column {
            WMenuRow { iconName: "board"; text: qsTr("Open"); onClicked: { cardMenu.close(); App.openBoard(cardMenu.card.boardId) } }
            WMenuRow { objectName: "menuRename"; enabled: !(cardMenu.card?.readOnly ?? false); iconName: "rename"; text: qsTr("Rename"); detail: "F2"; onClicked: { cardMenu.close(); Qt.callLater(cardMenu.card.rename) } }
            WMenuRow { objectName: "menuReveal"; iconName: "folder"; text: qsTr("Reveal in File Explorer"); onClicked: { cardMenu.close(); App.revealBoard(cardMenu.card.boardId) } }
            WMenuRow { objectName: "menuDelete"; danger: true; iconName: "trash"; text: qsTr("Delete"); detail: qsTr("Del"); onClicked: { cardMenu.close(); deleteDialog.ask(cardMenu.card) } }
        }
    }
    WDialog {
        id: deleteDialog
        objectName: "deleteDialog"
        property string boardId
        property string boardTitle
        // Copies, because the card may go away meanwhile.
        function ask(card) { boardId = card.boardId; boardTitle = card.title; open() }
        title: qsTr("Delete this board?")
        onOpened: confirm.forceActiveFocus(Qt.TabFocusReason)
        onClosed: if (App.screen === "home") grid.forceActiveFocus()
        WLabel { width: parent.width; text: qsTr("“%1” will be moved to the Recycle Bin.").arg(deleteDialog.boardTitle) }
        buttons: [
            WButton { objectName: "deleteCancel"; text: qsTr("Cancel"); onClicked: deleteDialog.close(); Keys.onReturnPressed: click(); Keys.onEnterPressed: click() },
            WButton { id: confirm; objectName: "deleteConfirm"; danger: true; text: qsTr("Delete"); onClicked: { deleteDialog.close(); App.removeBoard(deleteDialog.boardId) } Keys.onReturnPressed: click(); Keys.onEnterPressed: click() }
        ]
    }
}
