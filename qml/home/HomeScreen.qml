import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"
import "../groups"
import "../live"

FocusScope {
    id: home
    property string tab: "boards" // "boards" | "groups"
    readonly property bool narrow: width < 860
    readonly property bool showingGroup: tab === "groups" && Cloud.hasCurrentGroup
    // The opening animation lets its logo land here and then the name appear beside it.
    readonly property Item landing: mark
    property real markShown: 1
    property real wordShown: 1
    signal stirred()                      // something else shows now, so the backdrop may move
    function enter() { top.enter(); body.enter() }
    function finish() { top.finish(); body.finish() }
    Reveal { id: top }
    Reveal { id: body }
    onTabChanged: { body.enter(); stirred() }
    onShowingGroupChanged: { top.enter(); body.enter(); stirred() }

    Item {
        id: mainHome
        anchors.fill: parent
        visible: !home.showingGroup

        // Top row: App title + My Boards | Groups toggle + Account / Settings
        Item {
            id: header
            anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 32; rightMargin: 32; topMargin: 20 }
            height: 40

            Row {
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                spacing: 22
                Item {
                    width: word.x + word.width; height: 40
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.role: Accessible.Heading
                    Accessible.name: "Veya"
                    BrandMark { id: mark; height: 38; anchors.verticalCenter: parent.verticalCenter; opacity: home.markShown }
                    Image {
                        id: word
                        x: mark.width + 9 - (1 - home.wordShown) * 14; y: 7
                        width: 72; height: 30
                        sourceSize: Qt.size(width, height)
                        source: "image://wbicon/veya-word/" + String(Theme.text).slice(-6)
                        opacity: home.wordShown
                        Accessible.ignored: true
                    }
                }
                WSegments {
                    id: homeTabs
                    opacity: top.part(0)
                    objectName: "homeTabs"
                    visible: Cloud.configured
                    anchors.verticalCenter: parent.verticalCenter
                    width: 212
                    name: qsTr("Section")
                    options: [
                        { value: "boards", text: qsTr("My Boards") },
                        { value: "groups", text: qsTr("Groups") }
                    ]
                    value: home.tab
                    onChosen: v => {
                        home.tab = v
                        if (v === "groups" && Cloud.signedIn) Cloud.refreshGroups()
                    }
                }
            }

            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.gap
                opacity: top.part(120)

                // Live Room button (when signed in)
                WButton {
                    objectName: "liveRoomBtn"
                    visible: Cloud.configured && Cloud.signedIn
                    iconName: "users"
                    text: qsTr("Live Room")
                    hint: qsTr("Create or join a real-time collaborative whiteboard")
                    onClicked: liveRoomDialog.openJoin()
                }

                // Signed-out Sign in button
                WButton {
                    objectName: "signInBtn"
                    visible: Cloud.configured && !Cloud.signedIn
                    iconName: "user"
                    busy: Cloud.signingIn
                    text: Cloud.signingIn ? qsTr("Signing in…") : qsTr("Sign in")
                    onClicked: Cloud.signingIn ? Cloud.cancelSignIn() : Cloud.signIn()
                }

                // Signed-in compact account button
                T.Button {
                    id: accountBtn
                    objectName: "accountBtn"
                    visible: Cloud.configured && Cloud.signedIn
                    implicitHeight: Theme.field
                    implicitWidth: acctRow.implicitWidth + 18
                    focusPolicy: Qt.TabFocus
                    hoverEnabled: true
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Account: %1").arg(Cloud.user.displayName || "")
                    onClicked: App.showSettingsPage(5)

                    background: Rectangle {
                        radius: height / 2
                        color: accountBtn.down ? Theme.pressed : accountBtn.hovered ? Theme.hover : Theme.surface
                        border { width: 1; color: accountBtn.hovered ? Theme.accent : Theme.line }
                        Behavior on color { ColorAnimation { duration: Theme.fast } }
                        Behavior on border.color { ColorAnimation { duration: Theme.fast } }
                        FocusRing { visible: accountBtn.visualFocus }
                    }
                    contentItem: Item {
                        Row {
                            id: acctRow
                            anchors.centerIn: parent
                            spacing: 8
                            Rectangle {
                                width: 22; height: 22; radius: 11
                                color: Theme.accentSoft
                                anchors.verticalCenter: parent.verticalCenter
                                Icon {
                                    anchors.centerIn: parent
                                    visible: !(Cloud.user.displayName || "").length
                                    name: "user"
                                    size: 13
                                    color: Theme.accent
                                }
                                Text {
                                    anchors.centerIn: parent
                                    visible: (Cloud.user.displayName || "").length > 0
                                    text: Cloud.initials(Cloud.user.displayName || "")
                                    color: Theme.accent
                                    font { pixelSize: 10; weight: Font.DemiBold }
                                    textFormat: Text.PlainText
                                }
                            }
                            Text {
                                visible: !home.narrow
                                width: Math.min(implicitWidth, 140)
                                text: Cloud.user.displayName || ""
                                color: Theme.text
                                font.pixelSize: Theme.fontSize
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }
                }

                WIconButton { objectName: "settings"; iconName: "settings"; hint: qsTr("Settings"); height: Theme.field; onClicked: App.showSettings() }
            }
        }

        // Second row: My Boards controls (Search, Sort, New board)
        Item {
            id: boardsBar
            visible: home.tab === "boards"
            anchors { left: parent.left; right: parent.right; top: header.bottom; leftMargin: 32; rightMargin: 32; topMargin: 14 }
            height: Theme.field
            opacity: body.part(0)
            transform: Translate { y: (1 - body.part(0)) * 10 }

            WTextField {
                id: search
                objectName: "search"
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                width: home.narrow ? 200 : 280
                iconName: "search"
                placeholderText: qsTr("Search boards")
                onTextChanged: App.boards.search = text
                Keys.onEscapePressed: { text = ""; grid.forceActiveFocus() }
                Keys.onDownPressed: grid.forceActiveFocus()
            }

            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.gap
                WButton {
                    objectName: "sort"
                    iconName: "sort"
                    text: App.boards.byName ? qsTr("By name") : qsTr("By date")
                    Accessible.name: qsTr("Sorted %1. Press to change").arg(text)
                    onClicked: App.boards.byName = !App.boards.byName
                }
                Row {
                    spacing: 4
                    WButton { objectName: "newBoard"; highlighted: true; iconName: "plus"; text: qsTr("New board"); hint: Prefs.backgroundPresets.all.length > 1 || Prefs.penPresets.all.length > 1 ? qsTr("With the default background and pens") : ""; onClicked: App.createBoard() }
                    WButton {
                        id: choose
                        objectName: "choosePreset"
                        highlighted: true; width: Theme.field; leftPadding: 8; rightPadding: 8
                        Accessible.name: qsTr("New board from presets")
                        hint: qsTr("Choose a background and pens")
                        onClicked: presetMenu.toggle(choose)
                        Icon { anchors.centerIn: parent; name: "chevron-down"; size: 18; color: Theme.flowText; rotation: presetMenu.visible ? 180 : 0; Behavior on rotation { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } } }
                    }
                }
            }
        }

        GridView {
            id: grid
            objectName: "boards"
            visible: home.tab === "boards"
            anchors { left: parent.left; right: parent.right; top: boardsBar.bottom; bottom: parent.bottom; leftMargin: 24; rightMargin: 24; topMargin: 14 }
            readonly property int columns: Math.max(1, Math.floor(width / 260))
            cellWidth: Math.floor(width / columns)
            cellHeight: Math.round((cellWidth - 32) * 0.625) + 84
            clip: true
            focus: home.tab === "boards"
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
                readonly property real there: body.part(50 + Math.min(index, 9) * 28)
                opacity: there
                layer.enabled: there < 1
                transform: Translate { y: (1 - cell.there) * 22 }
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
            displaced: Transition { NumberAnimation { properties: "x,y"; duration: Theme.slow; easing.type: Easing.OutCubic } }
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
            visible: home.tab === "boards" && App.boards.count === 0
            anchors.centerIn: grid
            width: Math.min(420, grid.width)
            spacing: 14
            opacity: body.part(60)
            transform: Translate { y: (1 - body.part(60)) * 22 }
            Icon { anchors.horizontalCenter: parent.horizontalCenter; visible: App.boards.total > 0; name: "search"; size: 72; color: Theme.faint }
            BrandMark { anchors.horizontalCenter: parent.horizontalCenter; visible: App.boards.total === 0; height: 112 }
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

        GroupsView {
            visible: home.tab === "groups"
            reveal: body
            anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom; topMargin: 4 }
        }
    }

    // Group detail screen when a group is open
    GroupDetailScreen {
        id: groupDetail
        anchors.fill: parent
        visible: home.showingGroup
        focus: home.showingGroup
        opacity: top.part(0)
        transform: Translate { x: (1 - top.part(0)) * 28 }
        reveal: body
    }

    WPopup {
        id: presetMenu
        objectName: "presetMenu"
        exclusive: true; above: false
        name: qsTr("New board from presets")
        padding: 10
        contentWidth: 270
        onAboutToShow: {
            backgroundChoice.chosen = Prefs.backgroundPresets.defaultIndex; backgroundChoice.reveal()
            penChoice.chosen = Prefs.penPresets.defaultIndex; penChoice.reveal()
        }
        contentItem: Column {
            spacing: 10
            PresetChoice { id: backgroundChoice; prefix: "newBackground"; title: qsTr("Background"); presets: Prefs.backgroundPresets; onPicked: i => chosen = i }
            Rectangle { width: parent.width; height: 1; color: Theme.line }
            PresetChoice { id: penChoice; prefix: "newPens"; title: qsTr("Pens"); presets: Prefs.penPresets; onPicked: i => chosen = i }
            WButton {
                objectName: "createFromPresets"
                width: parent.width
                highlighted: true; iconName: "plus"; text: qsTr("Create board")
                onClicked: { presetMenu.close(); App.createBoard(backgroundChoice.chosen, penChoice.chosen) }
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
            WMenuRow { objectName: "menuShare"; visible: Cloud.signedIn; enabled: !Cloud.transferActive; iconName: "share"; text: qsTr("Share to group…"); onClicked: { cardMenu.close(); shareBoardDialog.openForBoard(cardMenu.card.boardId, cardMenu.card.title) } }
            WMenuRow { objectName: "menuGoLive"; visible: Cloud.configured && Cloud.signedIn; iconName: "users"; text: qsTr("Start live room…"); onClicked: { cardMenu.close(); liveRoomDialog.openCreateFromBoard(cardMenu.card.boardId, cardMenu.card.title) } }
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
        onClosed: if (App.screen === "home" && home.tab === "boards") grid.forceActiveFocus()
        WLabel { width: parent.width; text: qsTr("“%1” will be moved to the Recycle Bin.").arg(deleteDialog.boardTitle) }
        buttons: [
            WButton { objectName: "deleteCancel"; text: qsTr("Cancel"); onClicked: deleteDialog.close(); Keys.onReturnPressed: click(); Keys.onEnterPressed: click() },
            WButton { id: confirm; objectName: "deleteConfirm"; danger: true; text: qsTr("Delete"); onClicked: { deleteDialog.close(); App.removeBoard(deleteDialog.boardId) } Keys.onReturnPressed: click(); Keys.onEnterPressed: click() }
        ]
    }
    ShareBoardDialog { id: shareBoardDialog }
    LiveRoomDialog { id: liveRoomDialog }
}
