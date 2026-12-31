import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

// Near the selection, always inside the window. Parent: the board screen.
Panel {
    id: bar
    property real topLimit: 68
    property real bottomLimit: 76          // height kept free below
    // Without a selection it stays where it was, because its popup may still be closing.
    property rect target
    Binding on target {
        when: bar.some && (Board.selectionRect.width > 0 || Board.selectionRect.height > 0)
        value: Board.selectionRect
        restoreMode: Binding.RestoreNone
    }
    readonly property bool some: (Board.selection.count ?? 0) > 0
    readonly property bool text: Board.selection.text === true
    readonly property bool onScreen: target.x < parent.width && target.x + target.width > 0
                                  && target.y < parent.height && target.y + target.height > 0
    visible: some && onScreen && !Board.readOnly && !Events.canvasPressed
    // Pops up beside the selection; goes at once, because a stroke may start below it.
    onVisibleChanged: if (visible && Theme.normal > 0) pop.restart(); else { pop.stop(); scale = 1; opacity = 1 }
    ParallelAnimation {
        id: pop
        NumberAnimation { target: bar; property: "opacity"; from: 0; to: 1; duration: Theme.fast }
        NumberAnimation { target: bar; property: "scale"; from: 0.9; to: 1; duration: Theme.normal; easing.type: Easing.OutBack }
    }
    width: row.width + 8; height: 44
    x: Math.round(Math.max(8, Math.min(parent.width - width - 8, target.x + target.width / 2 - width / 2)))
    y: {
        const above = target.y - 46 - height             // the rotation handle is up there
        const below = target.y + target.height + (Board.selection.rotated ? 46 : 20)
        const last = parent.height - bottomLimit - height
        return Math.round(above >= topLimit ? Math.min(above, last) : below <= last ? Math.max(below, topLimit) : topLimit)
    }
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Selection")

    component Separator: Item { width: 9; height: 36; Rectangle { x: 4; y: 6; width: 1; height: 24; color: Theme.line } }
    component Small: WIconButton { width: 36; height: 36 }

    Row {
        id: row
        x: 4; y: 4
        WIconButton {
            id: colorButton
            objectName: "selColor"
            width: 36; height: 36
            visible: Board.selection.ink === true || bar.text
            hint: bar.text && !Board.selection.ink ? qsTr("Text color") : qsTr("Color")
            readonly property bool ofText: bar.text && !Board.selection.ink
            readonly property bool mixed: ofText && Board.format.mixedColor === true
            readonly property color shown: ofText && !mixed ? Board.format.color : Board.selection.color ?? "black"
            onClicked: colorPopup.toggle(colorButton)
            Rectangle { anchors.centerIn: parent; width: 20; height: 20; radius: 10; color: colorButton.shown; border { width: 1; color: Theme.edge } visible: !colorButton.mixed }
            Row {      // several colors
                objectName: "mixedColor"
                visible: colorButton.mixed; anchors.centerIn: parent
                Repeater { model: ["#d13438", "#107c41", "#1f5fd0"]; Rectangle { required property color modelData; width: 7; height: 20; color: modelData } }
            }
        }
        WIconButton {
            id: fillButton
            objectName: "selFill"
            width: 36; height: 36
            visible: Board.selection.note === true
            hint: qsTr("Color of the note")
            onClicked: fillPopup.toggle(fillButton)
            Rectangle { anchors.centerIn: parent; width: 20; height: 20; radius: 3; color: Board.selection.fill ?? "white"; border { width: 1; color: Theme.edge } }
        }
        WIconButton {
            id: styleButton
            objectName: "selLineStyle"
            width: 36; height: 36
            visible: Board.selection.shape === true
            iconName: ["line-solid", "line-dashed", "line-dotted"][Board.selection.lineStyle] ?? "line-dashed"
            hint: qsTr("Line style")
            onClicked: stylePopup.toggle(styleButton)
        }
        Separator { visible: bar.text }
        Row {
            visible: bar.text
            WMenuRow {
                id: fontButton
                objectName: "selFont"
                width: 122; height: 36
                Accessible.role: Accessible.ButtonDropDown
                Accessible.name: qsTr("Font: %1").arg(Board.format.family || qsTr("several"))
                onClicked: fontPopup.toggle(fontButton)
                Text {
                    anchors { fill: parent; leftMargin: 8; rightMargin: 24 }
                    objectName: "selFontText"
                    text: Board.format.family ?? ""; font.pixelSize: 13; color: Theme.text
                    elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                }
                Icon { name: "chevron-down"; size: 14; color: Theme.subtle; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } }
            }
            WMenuRow {
                id: sizeButton
                objectName: "selSize"
                width: 58; height: 36
                Accessible.role: Accessible.ButtonDropDown
                readonly property string shown: Board.format.size > 0 ? Math.round(Board.format.size) : ""
                Accessible.name: qsTr("Text size: %1").arg(shown || qsTr("several"))
                onClicked: sizePopup.toggle(sizeButton)
                Text { anchors { fill: parent; leftMargin: 8 } objectName: "selSizeText"; text: sizeButton.shown; font.pixelSize: 13; color: Theme.text; verticalAlignment: Text.AlignVCenter }
                Icon { name: "chevron-down"; size: 14; color: Theme.subtle; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } }
            }
            Repeater {
                model: [{ id: "bold", hint: qsTr("Bold") }, { id: "italic", hint: qsTr("Italic") }, { id: "underline", hint: qsTr("Underline") }]
                Small {
                    required property var modelData
                    objectName: "sel-" + modelData.id
                    iconName: modelData.id; hint: modelData.hint; shortcut: App.shortcut(modelData.id)
                    active: Board.format[modelData.id] === true
                    onClicked: Board.run(modelData.id)
                }
            }
        }
        Separator { visible: colorButton.visible || bar.text }
        Small { objectName: "selDuplicate"; visible: !Board.textActive; iconName: "duplicate"; hint: qsTr("Duplicate"); shortcut: App.shortcut("duplicate"); onClicked: Board.run("duplicate") }
        Small { objectName: "selFront"; visible: !Board.textActive; iconName: "front"; hint: qsTr("To front"); shortcut: App.shortcut("toFront"); onClicked: Board.run("toFront") }
        Small { objectName: "selBack"; visible: !Board.textActive; iconName: "to-back"; hint: qsTr("To back"); shortcut: App.shortcut("toBack"); onClicked: Board.run("toBack") }
        Small { objectName: "selDelete"; iconName: "trash"; iconColor: Theme.danger; hint: qsTr("Delete"); shortcut: qsTr("Del"); onClicked: Board.run("delete") }
    }

    WPopup {
        id: colorPopup
        objectName: "selColorPopup"
        name: qsTr("Color")
        above: false
        contentItem: ColorPicker { value: colorButton.shown; onPicked: c => Board.recolor(c) }
    }
    WPopup {
        id: stylePopup
        objectName: "selLineStylePopup"
        name: qsTr("Line style")
        above: false
        padding: 8
        contentItem: LineStyles { objectName: "selLineStyles"; width: 192; value: Board.selection.lineStyle; onChosen: v => { Board.setLineStyle(v); stylePopup.close() } }
    }
    WPopup {
        id: fillPopup
        objectName: "selFillPopup"
        name: qsTr("Color of the note")
        above: false
        padding: 10
        contentItem: NoteColors { value: Board.selection.fill ?? "white"; onPicked: c => { Board.setNoteFill(c); fillPopup.close() } }
    }
    component ListPopup: WPopup {
        id: lp
        property var entries: []
        property var current
        signal chosen(var value)
        above: false
        focus: !Board.textActive          // the text being written keeps the keyboard
        padding: 6
        height: Math.min(332, entries.length * 34 + 12)
        contentItem: ListView {
            id: list
            clip: true
            model: lp.visible ? lp.entries : null
            boundsBehavior: Flickable.StopAtBounds
            // Without a value, because the texts differ, nothing is marked.
            onModelChanged: if (count) { currentIndex = lp.entries.indexOf(lp.current); positionViewAtIndex(Math.max(0, currentIndex), ListView.Center) }
            focus: true
            keyNavigationEnabled: true
            Keys.onReturnPressed: if (currentIndex >= 0) { lp.chosen(lp.entries[currentIndex]); lp.close() }
            WScrollBar { id: scroll; orientation: Qt.Vertical; anchors { right: parent.right; top: parent.top; bottom: parent.bottom } size: list.visibleArea.heightRatio; position: list.visibleArea.yPosition; onPositionChanged: if (pressed) list.contentY = position * list.contentHeight + list.originY }
            delegate: WMenuRow {
                id: entry
                required property var modelData
                required property int index
                width: list.width - 10; height: 34
                text: ""
                Accessible.name: String(modelData)
                onClicked: { lp.chosen(modelData); lp.close() }
                Rectangle { z: -1; anchors.fill: parent; radius: Theme.smallRadius; color: Theme.accentSoft; visible: lp.current === entry.modelData || (list.activeFocus && entry.ListView.isCurrentItem) }
                Text { anchors { fill: parent; leftMargin: 10 } text: entry.modelData; font.pixelSize: 13; color: Theme.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter }
            }
        }
    }
    ListPopup {
        id: fontPopup
        objectName: "fontPopup"
        name: qsTr("Font")
        width: 240
        onAboutToShow: if (!entries.length) entries = App.fontFamilies()
        current: Board.format.family
        onChosen: v => Board.applyFormat({ family: v })
    }
    ListPopup {
        id: sizePopup
        objectName: "sizePopup"
        name: qsTr("Text size")
        width: 84
        entries: [10, 12, 14, 16, 18, 20, 24, 28, 32, 40, 48, 64, 80, 96, 128]
        current: Math.round(Board.format.size ?? 0)
        onChosen: v => Board.applyFormat({ size: v })
    }
}
