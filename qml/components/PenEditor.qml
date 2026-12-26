import QtQuick
import Whiteboard.Ui
import ".."

// Edits one pen of a list, on a board or in a pen preset.
Row {
    id: root
    property var pens
    property int index: -1
    property var pen: ({})
    signal done()                   // the pen was deleted
    signal moved(int index)         // a duplicate was made and is now edited
    function read() { pen = pens && index >= 0 ? pens.get(index) : ({}) }
    onIndexChanged: read()
    onPensChanged: read()
    Component.onCompleted: read()
    Connections { target: root.pens ?? null; function onEdited() { root.read() } }

    readonly property var textures: [qsTr("Normal"), qsTr("Ink"), qsTr("Pencil"), qsTr("Highlighter")]
    readonly property var range: pens ? pens.thicknessRange(pen.texture ?? 0) : ({ from: 0.5, to: 24 })
    // A highlighter is much wider than a pen, so changing between them picks a usual width.
    function changeTexture(t) {
        const v = { texture: t }
        if ((t === 3) !== (pen.texture === 3)) v.thickness = t === 3 ? 20 : 3
        pens.set(index, v)
    }
    spacing: 20

    Column {
        width: 232
        spacing: 11
        WTextField {
            objectName: "penName"
            width: parent.width
            name: qsTr("Name of the pen")
            maximumLength: 60
            text: root.pen.name ?? ""
            onEditingFinished: { root.pens.set(root.index, { name: text }); text = Qt.binding(() => root.pen.name ?? "") }
        }
        Rectangle {
            width: parent.width; height: 68; radius: Theme.smallRadius
            color: picker.current.hslLightness > 0.85 && (root.pen.texture ?? 0) !== 3 ? "#3a4048" : "#ffffff"
            border { width: 1; color: Theme.line }
            PenPreview {
                objectName: "penPreview"
                anchors.fill: parent
                texture: root.pen.texture ?? 0
                thickness: slider.value
                color: picker.current
            }
        }
        Column {
            width: parent.width
            spacing: 2
            Item {
                width: parent.width; height: 18
                WLabel { text: qsTr("Thickness") }
                WLabel { anchors.right: parent.right; subtle: true; text: slider.value.toFixed(slider.value < 10 ? 1 : 0) }
            }
            WSlider {
                id: slider
                objectName: "penThickness"
                width: parent.width
                name: qsTr("Thickness")
                from: root.range.from; to: root.range.to
                stepSize: 0.5
                value: root.pen.thickness ?? 3
                onSettled: v => { root.pens.set(root.index, { thickness: v }); value = Qt.binding(() => root.pen.thickness ?? 3) }
            }
        }
        Grid {
            columns: 2; spacing: 6
            Repeater {
                model: root.textures
                WChoice {
                    required property string modelData
                    required property int index
                    objectName: "penTexture" + index
                    width: 113; height: 34
                    text: modelData
                    checked: (root.pen.texture ?? 0) === index
                    onClicked: root.changeTexture(index)
                }
            }
        }
        Row {
            spacing: Theme.gap
            WButton {
                objectName: "penDuplicate"
                iconName: "duplicate"; text: qsTr("Duplicate")
                leftPadding: 10; rightPadding: 10
                enabled: root.pens ? root.pens.canAdd : false
                hint: enabled ? "" : qsTr("A board has at most 10 pens")
                onClicked: root.moved(root.pens.duplicate(root.index))
            }
            WButton {
                objectName: "penDelete"
                iconName: "trash"; text: qsTr("Delete")
                leftPadding: 10; rightPadding: 10
                enabled: root.pens ? root.pens.canRemove : false
                onClicked: if (root.pens.remove(root.index)) root.done()
            }
        }
    }
    ColorPicker {
        id: picker
        objectName: "penColor"
        value: root.pen.color ?? "black"
        onPicked: c => root.pens.set(root.index, { color: c })
    }
}
