// Categories, search and the last used emojis. Click: picked(code). Drag: places it on the board directly.
import QtQuick
import QtQuick.Controls.Basic
import Whiteboard.Content

Item {
    id: picker
    signal picked(string code)
    property bool blocksCanvas: true
    readonly property var model: Content.emoji
    readonly property bool searching: field.text.trim().length > 0
    readonly property bool dark: Application.styleHints.colorScheme === Qt.ColorScheme.Dark    // as in Theme.qml
    readonly property color accent: dark ? "#6fd5af" : "#1a6a7e"
    readonly property color ink: dark ? "#eef8ee" : "#1f113c"
    readonly property color subtle: dark ? "#aab6cd" : "#565b7a"
    readonly property color hover: dark ? "#2c214e" : "#eaf5f0"
    implicitWidth: 376; implicitHeight: 400
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Emojis")

    function source(code) { return code ? "qrc:/wb/emoji/" + code + ".svg" : "" }
    function pick(code) { Content.remember(code); picker.picked(code) }
    function start() {                        // each time the picker opens
        field.clear()
        if (model.group < 0) model.refresh()
        grid.positionViewAtBeginning()
        field.forceActiveFocus()
    }
    Component.onCompleted: {
        model.search = ""
        model.group = -1
        model.refresh()
        if (model.count === 0) model.group = 0
        if (visible) start()
    }
    onVisibleChanged: if (visible) start()

    TextField {
        id: field
        objectName: "search"
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 36
        leftPadding: 10; rightPadding: 10
        font.pixelSize: 14
        color: picker.ink
        selectionColor: picker.accent; selectedTextColor: picker.dark ? "#1f113c" : "white"
        placeholderText: qsTr("Search emojis"); placeholderTextColor: picker.subtle
        selectByMouse: true
        maximumLength: 60
        Accessible.name: placeholderText
        background: Rectangle {
            radius: height / 2; color: picker.dark ? "#21163e" : "white"
            border { width: field.activeFocus ? 2 : 1; color: field.activeFocus ? picker.accent : picker.dark ? "#6f6b9b" : "#86a3ab" }
        }
        onTextChanged: { picker.model.search = text; grid.currentIndex = searchable() ? 0 : -1; grid.positionViewAtBeginning() }
        function searchable() { return picker.searching && picker.model.count > 0 }
        Keys.onReturnPressed: if (searchable()) picker.pick(grid.currentItem.code)
        Keys.onDownPressed: { grid.forceActiveFocus(); if (grid.currentIndex < 0) grid.currentIndex = 0 }
        KeyNavigation.tab: tabs
    }

    Row {
        id: tabs
        objectName: "tabs"
        anchors { left: parent.left; right: parent.right; top: field.bottom; topMargin: 8 }
        activeFocusOnTab: true
        readonly property int count: Content.groups.length + 1
        Accessible.role: Accessible.PageTabList
        Accessible.name: qsTr("Categories")
        function show(group) { field.clear(); picker.model.group = group; grid.currentIndex = -1; grid.positionViewAtBeginning() }
        Keys.onLeftPressed: show(Math.max(-1, picker.model.group - 1))
        Keys.onRightPressed: show(Math.min(count - 2, picker.model.group + 1))
        Repeater {
            model: tabs.count
            Item {
                id: tab
                required property int index
                readonly property int group: index - 1
                readonly property string name: group < 0 ? qsTr("Last used") : Content.groups[group]
                readonly property bool current: !picker.searching && picker.model.group === group
                width: tabs.width / tabs.count; height: 36
                Accessible.role: Accessible.PageTab
                Accessible.name: name
                Accessible.selected: current
                Accessible.onPressAction: tabs.show(group)
                Rectangle {
                    anchors { fill: parent; margins: 1 }
                    radius: 12
                    color: tab.current ? (picker.dark ? "#1f3e56" : "#d9f4e6") : over.hovered ? picker.hover : "transparent"
                    border { width: tab.current && tabs.activeFocus ? 2 : 0; color: picker.accent }
                }
                Image {
                    visible: tab.group >= 0
                    anchors.centerIn: parent
                    width: 20; height: 20
                    sourceSize: Qt.size(20 * Screen.devicePixelRatio, 20 * Screen.devicePixelRatio)
                    source: tab.group >= 0 ? picker.source(Content.groupIcons[tab.group]) : ""
                    asynchronous: true
                }
                Item {                        // a clock
                    visible: tab.group < 0
                    anchors.centerIn: parent
                    width: 18; height: 18
                    Rectangle { anchors.fill: parent; radius: 9; color: "transparent"; border { width: 1.5; color: picker.subtle } antialiasing: true }
                    Rectangle { x: 8.25; y: 4; width: 1.5; height: 5.75; radius: 0.75; color: picker.subtle }
                    Rectangle { x: 8.25; y: 8.25; width: 5; height: 1.5; radius: 0.75; color: picker.subtle }
                }
                HoverHandler { id: over }
                TapHandler { onTapped: tabs.show(tab.group) }
                Connections { target: over; function onHoveredChanged() { tip.show(over.hovered, tab, tab.name) } }
            }
        }
    }

    GridView {
        id: grid
        objectName: "grid"
        anchors { left: parent.left; right: parent.right; top: tabs.bottom; bottom: parent.bottom; topMargin: 8 }
        readonly property int columns: Math.floor((width - 12) / 40)
        cellWidth: Math.floor((width - 12) / columns); cellHeight: 40
        cacheBuffer: 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        currentIndex: -1
        keyNavigationEnabled: true
        highlightMoveDuration: 0
        reuseItems: true
        model: picker.model
        ScrollBar.vertical: ScrollBar { policy: grid.contentHeight > grid.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Emojis")
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
        Keys.onReturnPressed: if (currentItem) picker.pick(currentItem.code)
        Keys.onSpacePressed: if (currentItem) picker.pick(currentItem.code)
        delegate: Item {
            id: cell
            required property int index
            required property string code
            required property string name
            width: grid.cellWidth; height: grid.cellHeight
            Accessible.role: Accessible.Button
            Accessible.name: name
            Accessible.onPressAction: picker.pick(code)
            Rectangle {
                anchors { fill: parent; margins: 1 }
                radius: 12
                color: mouse.containsMouse ? picker.hover : "transparent"
                border { width: cell.GridView.isCurrentItem && (grid.activeFocus || picker.searching) ? 2 : 0; color: picker.accent }
            }
            Image {
                anchors.centerIn: parent
                width: 28; height: 28
                sourceSize: Qt.size(28 * Screen.devicePixelRatio, 28 * Screen.devicePixelRatio)
                source: picker.source(cell.code)
                asynchronous: true
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                property point from
                property bool dragging
                onContainsMouseChanged: tip.show(containsMouse, cell, cell.name)
                onPressed: e => { tip.show(false, cell); from = Qt.point(e.x, e.y); dragging = false }
                onPositionChanged: e => {
                    if (!pressed) return
                    if (!dragging && Math.hypot(e.x - from.x, e.y - from.y) > 8) {
                        dragging = true
                        ghost.code = cell.code
                        ghost.parent = picker.Window.window.contentItem   // the Overlay would keep presses from the canvas
                    }
                    if (dragging) ghost.at = mapToItem(ghost.parent, e.x, e.y)
                }
                onReleased: e => {
                    if (!dragging) { if (containsMouse) picker.pick(cell.code); return }
                    ghost.code = ""
                    const p = mapToItem(picker, e.x, e.y)
                    if (!picker.contains(p)) Content.dropEmoji(cell.code, mapToItem(null, e.x, e.y))
                }
                onCanceled: ghost.code = ""
            }
        }
    }
    Text {
        anchors.centerIn: grid
        width: grid.width - 32
        visible: grid.count === 0
        text: picker.searching ? qsTr("No emoji found.") : qsTr("Emojis you use appear here.")
        color: picker.subtle; font.pixelSize: 14
        horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
    }

    Rectangle {                               // not a ToolTip: popups take the next press away from the canvas
        id: tip
        property Item over
        visible: false
        z: 10
        width: Math.min(label.implicitWidth, picker.width - 20) + 16; height: 26; radius: 10
        color: picker.dark ? "#264e7c" : "#264e7c"
        function show(on, item, text) {
            if (!on && over !== item) return
            visible = false
            over = on ? item : null
            if (on) { label.text = text; wait.restart() } else wait.stop()
        }
        Timer {
            id: wait
            interval: 600
            onTriggered: {
                if (!tip.over) return
                const p = tip.over.mapToItem(picker, tip.over.width / 2, 0)
                tip.x = Math.max(0, Math.min(picker.width - tip.width, p.x - tip.width / 2))
                tip.y = p.y - tip.height - 2
                tip.visible = true
            }
        }
        Text {
            id: label
            anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight; textFormat: Text.PlainText
            color: "white"; font.pixelSize: 12
        }
    }

    Image {                                   // follows the cursor while dragging
        id: ghost
        objectName: "ghost"
        property string code
        property point at
        visible: code !== ""
        x: at.x - width / 2; y: at.y - height / 2; z: 2000000
        width: 64; height: 64
        opacity: 0.8
        sourceSize: Qt.size(64 * Screen.devicePixelRatio, 64 * Screen.devicePixelRatio)
        source: picker.source(code)
    }
}
