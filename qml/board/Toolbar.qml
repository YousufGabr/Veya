import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// The bottom toolbar. What does not fit into "available" moves into the menu at its end, from the right.
Panel {
    id: bar
    property real available: 1000
    property FilePicker files
    readonly property bool popupOpen: morePopup.visible

    readonly property var tools: [
        { id: "shapes", icon: "shapes", hint: qsTr("Shapes"), uses: ["shape", "arrow"] },
        { id: "text", icon: "text", hint: qsTr("Text"), uses: ["text"] },
        { id: "note", icon: "note", hint: qsTr("Sticky note"), uses: ["note"] },
        { id: "emoji", icon: "emoji", hint: qsTr("Emoji"), uses: ["emoji"] },
        { id: "insert", icon: "insert", hint: qsTr("Insert"), uses: [] }]
    readonly property int penWidth: 34
    readonly property int pens: Board.pens.count
    readonly property real space: available - 24
    readonly property real fixed: 2 * Theme.cell + 2 * 13
    readonly property bool complete: fixed + pens * penWidth + 6 * Theme.cell <= space
    readonly property real room: space - fixed - (complete ? 0 : Theme.cell)
    readonly property int shownPens: Math.max(1, Math.min(pens, Math.floor(room / penWidth)))
    readonly property bool showAdd: room - pens * penWidth >= Theme.cell
    readonly property int shownTools: Math.max(0, Math.min(5, Math.floor((room - pens * penWidth - Theme.cell) / Theme.cell)))

    width: row.width + 24; height: 56
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Tools")

    function anchorOf(button) { return morePopup.visible ? more : button }
    function show(popup, button) {
        const from = anchorOf(button)
        morePopup.close()
        popup.toggle(from)
    }
    function editPen(index, button) {
        const from = anchorOf(button)
        morePopup.close()
        const same = penPopup.visible && penPopup.index === index
        penPopup.index = index
        if (same) { penPopup.close(); return }
        penPopup.opener = from
        penPopup.open()
    }
    function addPen(button) {
        const i = Board.pens.add()
        if (i < 0) return
        Board.usePen(i)
        editPen(i, button)
    }
    function activate(id, button) {
        if (id === "shapes") { Board.useShape(Board.shapeKind); show(shapesPopup, button) }
        else if (id === "text") { Board.useTool("text"); morePopup.close() }
        else if (id === "note") { Board.useNote(Board.noteFill); show(notePopup, button) }
        else if (id === "emoji") {
            if (App.exists(emojiPopup.address)) show(emojiPopup, button)
            else { Board.useTool("emoji", { code: "1f600" }); morePopup.close() }
        } else if (id === "insert") show(insertPopup, button)
    }

    component Separator: Rectangle { width: 1; height: 28; color: Theme.line; anchors.verticalCenter: parent.verticalCenter }
    component Tool: ToolButton {
        required property var modelData
        objectName: "tool-" + modelData.id
        iconName: modelData.id === "shapes" ? ({ doubleArrow: "double-arrow" })[Board.shapeKind] ?? (active ? Board.shapeKind : "shapes") : modelData.icon
        hint: modelData.hint
        tools: modelData.uses
        onClicked: bar.activate(modelData.id, this)
    }
    component Pen: PenButton {
        id: pen
        objectName: "pen-" + index
        onMenu: bar.editPen(index, pen)
    }
    component AddPen: WIconButton {
        objectName: "addPen"
        iconName: "plus"
        hint: enabled ? qsTr("Add a pen") : qsTr("A board has at most 10 pens")
        enabled: Board.pens.canAdd
        onClicked: bar.addPen(this)
    }

    Row {
        id: row
        x: 12; height: parent.height
        ToolButton {
            objectName: "tool-select"
            iconName: "select"; hint: qsTr("Select"); shortcut: App.shortcut("select")
            tools: ["select"]
            anchors.verticalCenter: parent.verticalCenter
            onClicked: Board.useTool("select")
        }
        Item { width: 13; height: parent.height; Separator { x: 6 } }
        Repeater {
            model: Board.pens
            Pen { visible: index < bar.shownPens; height: row.height - 1 }
        }
        AddPen { visible: bar.showAdd; anchors.verticalCenter: parent.verticalCenter }
        Item { width: 13; height: parent.height; Separator { x: 6 } }
        ToolButton {
            id: eraser
            objectName: "tool-erase"
            hint: qsTr("Eraser"); shortcut: App.shortcut("eraser")
            tools: ["erase"]
            height: parent.height - 1          // the border of the bar stays visible
            clip: true
            // Stands in the bar like the pens.
            background: Item {
                ActiveSpot {
                    anchors { fill: parent; topMargin: 8; bottomMargin: 8; leftMargin: 1; rightMargin: 1 }
                    radius: 14
                    active: eraser.active; hovered: eraser.hovered; down: eraser.down
                    FocusRing { visible: eraser.visualFocus; anchors.margins: 0; radius: 14 }
                }
                Image {
                    x: 6; y: eraser.active ? 8 : eraser.hovered ? 14 : 17
                    width: 28; height: 48
                    sourceSize: Qt.size(28, 48)
                    source: Prefs.eraseMode === 1 ? "image://wbicon/eraser-body-object/000000" : "image://wbicon/eraser-body/000000"
                    Accessible.ignored: true
                    Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutBack } }
                }
            }
            onClicked: if (active && Board.clickTool() === "erase") eraserPopup.toggle(eraser); else Board.useTool("erase")
            onPressAndHold: eraserPopup.toggle(eraser)
            TapHandler { acceptedButtons: Qt.RightButton; onTapped: eraserPopup.toggle(eraser) }
        }
        Repeater {
            model: bar.tools
            Tool { required property int index; visible: index < bar.shownTools; anchors.verticalCenter: parent.verticalCenter }
        }
        WIconButton {
            id: more
            objectName: "more"
            visible: !bar.complete
            iconName: "more"; hint: qsTr("More tools")
            anchors.verticalCenter: parent.verticalCenter
            onClicked: morePopup.toggle(more)
        }
    }

    WPopup {
        id: morePopup
        name: qsTr("More tools")
        // At most 6 in a row.
        contentWidth: Math.min(6, Math.max(1, (bar.pens - bar.shownPens) + 5 - bar.shownTools + (bar.showAdd ? 0 : 1))) * Theme.cell
        contentItem: Flow {
            Repeater {
                model: morePopup.visible ? Board.pens : null
                Pen { visible: index >= bar.shownPens; width: Theme.cell; objectName: "" }
            }
            AddPen { visible: !bar.showAdd; height: 56; objectName: "" }
            Repeater {
                model: morePopup.visible ? bar.tools : null
                Tool { required property int index; visible: index >= bar.shownTools; height: 56 }
            }
        }
    }
    WPopup {
        id: penPopup
        objectName: "penPopup"
        property int index: 0
        name: qsTr("Pen")
        contentItem: PenEditor {
            pens: penPopup.visible ? Board.pens : null
            index: penPopup.index
            onDone: penPopup.close()
            onMoved: i => { Board.usePen(i); penPopup.index = i }
        }
    }
    WPopup {
        id: eraserPopup
        objectName: "eraserPopup"
        name: qsTr("Eraser")
        contentItem: Column {
            spacing: 12
            WSegments {
                objectName: "eraseMode"
                width: 280
                name: qsTr("Eraser")
                options: [{ value: 0, text: qsTr("Normal"), icon: "eraser" }, { value: 1, text: qsTr("Object"), icon: "eraser-object" }]
                value: Prefs.eraseMode
                onChosen: v => Prefs.eraseMode = v
            }
            WLabel {
                subtle: true; width: 280
                text: Prefs.eraseMode === 1 ? qsTr("Deletes every line, shape or object it touches.") : qsTr("Erases only what the circle touches.")
            }
            Row {
                spacing: 10
                Item {
                    width: 72; height: 72
                    Rectangle {
                        anchors.centerIn: parent
                        // Large sizes are shown smaller; the number tells the real one.
                        width: Math.min(70, size.value); height: width; radius: width / 2
                        color: "#ffffff"
                        border { width: 1; color: Theme.subtle }
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Item {
                        width: 198; height: 18
                        WLabel { text: qsTr("Size") }
                        WLabel { subtle: true; text: Math.round(size.value); anchors.right: parent.right }
                    }
                    WSlider {
                        id: size
                        objectName: "eraserSize"
                        width: 198
                        name: qsTr("Size of the eraser")
                        from: 4; to: 200; stepSize: 1
                        value: Prefs.eraserSize
                        onSettled: v => { Prefs.eraserSize = v; value = Qt.binding(() => Prefs.eraserSize) }
                    }
                }
            }
            Item {
                width: 280
                height: Math.max(adaptiveLabel.implicitHeight, adaptiveSwitch.implicitHeight)
                Column {
                    id: adaptiveLabel
                    anchors { left: parent.left; right: adaptiveSwitch.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    WLabel { width: parent.width; text: qsTr("Adaptive size") }
                    WLabel { width: parent.width; subtle: true; text: qsTr("Grows when erasing quickly.") }
                }
                WSwitch {
                    id: adaptiveSwitch
                    objectName: "adaptiveEraser"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    name: qsTr("Adaptive eraser size")
                    checked: Prefs.adaptiveEraser
                    onToggled: { Prefs.adaptiveEraser = checked; checked = Qt.binding(() => Prefs.adaptiveEraser) }
                }
            }
        }
    }
    WPopup {
        id: shapesPopup
        objectName: "shapesPopup"
        name: qsTr("Shapes")
        padding: 8
        contentItem: Column {
          spacing: 8
          Row {
            Repeater {
                model: [{ kind: "line", icon: "line", hint: qsTr("Line") }, { kind: "arrow", icon: "arrow", hint: qsTr("Arrow"), key: "arrow" },
                        { kind: "doubleArrow", icon: "double-arrow", hint: qsTr("Double arrow"), key: "doubleArrow" },
                        { kind: "rectangle", icon: "rectangle", hint: qsTr("Rectangle") }, { kind: "ellipse", icon: "ellipse", hint: qsTr("Ellipse") },
                        { kind: "triangle", icon: "triangle", hint: qsTr("Triangle") }, { kind: "diamond", icon: "diamond", hint: qsTr("Diamond") }]
                WIconButton {
                    required property var modelData
                    objectName: "shape-" + modelData.kind
                    iconName: modelData.icon; hint: modelData.hint
                    shortcut: modelData.key ? App.shortcut(modelData.key) : ""
                    active: Board.shapeKind === modelData.kind
                    onClicked: { Board.useShape(modelData.kind); shapesPopup.close() }
                }
            }
          }
          LineStyles { objectName: "shapeLineStyle"; width: parent.width; value: Board.lineStyle; onChosen: v => Board.useLineStyle(v) }
        }
    }
    WPopup {
        id: notePopup
        objectName: "notePopup"
        name: qsTr("Color of the note")
        padding: 10
        contentItem: NoteColors { value: Board.noteFill; onPicked: c => { Board.useNote(c); notePopup.close() } }
    }
    WPopup {
        id: emojiPopup
        objectName: "emojiPopup"
        readonly property string address: "qrc:/wb/content/EmojiPicker.qml"
        name: qsTr("Emoji")
        padding: 8
        property bool used: false          // made at the first opening, then kept
        onAboutToShow: used = true
        width: 392
        height: Math.min(416, (T.Overlay.overlay ? T.Overlay.overlay.height : 600) - 100)
        contentItem: OptionalPart {
            address: emojiPopup.address
            active: emojiPopup.used
            onLoaded: item.picked.connect(code => { Board.useTool("emoji", { code: code }); emojiPopup.close() })
        }
    }
    WPopup {
        id: insertPopup
        objectName: "insertPopup"
        name: qsTr("Insert")
        padding: 6
        contentWidth: 230
        contentItem: Column {
            WMenuRow {
                iconName: "image"; text: qsTr("Picture or PDF…")
                onClicked: {
                    insertPopup.close()
                    bar.files.openFiles(qsTr("Insert"), [qsTr("Pictures and PDF files (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.svg *.pdf)"), qsTr("All files (*)")],
                                        urls => Board.insertFiles(urls))
                }
            }
            WMenuRow { iconName: "clipboard"; text: qsTr("Paste"); detail: App.shortcut("paste"); onClicked: { insertPopup.close(); Board.run("paste") } }
        }
    }
}
