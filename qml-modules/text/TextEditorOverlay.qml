// The text being edited, on top of the canvas. Fills the canvas; everything is done by TextEditor (C++).
import QtQuick
import Whiteboard.Text

Item {
    id: overlay
    visible: TextEditor.active

    Item {
        id: box
        x: TextEditor.position.x
        y: TextEditor.position.y
        width: TextEditor.boxSize.width
        height: TextEditor.boxSize.height
        rotation: TextEditor.rotation
        transformOrigin: Item.TopLeft

        // Presses here belong to the editor. A little larger than the text, so that small texts can be hit.
        MouseArea {
            property bool blocksCanvas: true
            anchors.fill: parent
            anchors.margins: -8
            cursorShape: Qt.IBeamCursor
            onPressed: mouse => {
                const p = mapToItem(edit, mouse.x, mouse.y)
                edit.forceActiveFocus()
                edit.cursorPosition = edit.positionAt(p.x, p.y)
            }
        }

        TextEdit {
            id: edit
            objectName: "textEdit"
            readonly property color tint: TextEditor.textColor
            x: TextEditor.textPosition.x
            y: TextEditor.textPosition.y
            width: TextEditor.textWidth
            scale: TextEditor.textScale
            transformOrigin: Item.TopLeft
            tabStopDistance: 80 * TextEditor.unit
            wrapMode: TextEditor.wraps ? TextEdit.Wrap : TextEdit.NoWrap
            // Formats are set through the document. As plain text, Qt itself never pastes foreign formats.
            textFormat: TextEdit.PlainText
            renderType: TextEditor.curves ? TextEdit.CurveRendering : TextEdit.QtRendering
            selectByMouse: true
            persistentSelection: true
            // Selected text keeps its color, so that a new color shows at once.
            selectedTextColor: tint
            selectionColor: tint.hslLightness > 0.6 ? "#26647a" : "#aee6d5"
            Keys.onShortcutOverride: event => event.accepted = TextEditor.wantsKey(event.key, event.modifiers, event.text)
            Keys.onPressed: event => event.accepted = TextEditor.key(event.key, event.modifiers)
            onCursorPositionChanged: blink.show()
            cursorDelegate: Rectangle {
                width: 1.5 / edit.scale
                color: edit.tint
                visible: edit.activeFocus && blink.on
            }
        }
    }
    Timer {
        id: blink
        property bool on: true
        function show() { on = true; if (running) restart() }
        interval: Application.styleHints.cursorFlashTime / 2
        repeat: true
        running: edit.activeFocus && interval > 0
        onTriggered: on = !on
    }
    Component.onCompleted: TextEditor.attach(overlay, edit)
}
