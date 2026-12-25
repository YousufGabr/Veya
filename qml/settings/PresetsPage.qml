import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

Column {
    id: page
    spacing: 14
    readonly property var preset: Prefs.preset
    readonly property bool wide: width >= 620
    PageTitle { text: qsTr("Presets"); bottomPadding: 0 }
    WLabel { width: parent.width; subtle: true; text: qsTr("A preset holds the background and pens of a new board. Changing it later leaves existing boards as they are.") }

    Flow {
        width: parent.width
        spacing: 10
        Repeater {
            model: Prefs.presets
            WChoice {
                id: card
                required property var modelData
                required property int index
                objectName: "presetCard-" + index
                width: 150; height: 104
                checked: Prefs.presetIndex === index
                Accessible.name: modelData.isDefault ? qsTr("%1, default preset").arg(modelData.name) : modelData.name
                onClicked: Prefs.presetIndex = index
                background: Rectangle {
                    radius: Theme.smallRadius
                    color: Theme.surface
                    border { width: card.checked ? 2 : 1; color: card.checked || card.hovered ? Theme.accent : Theme.line }
                    FocusRing { visible: card.visualFocus }
                }
                contentItem: Item {
                    Rectangle {
                        x: 8; y: 8; width: parent.width - 16; height: 52; radius: 6
                        clip: true
                        color: card.modelData.background
                        border { width: 1; color: Theme.line }
                        Row {
                            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 8 }
                            spacing: 3
                            Repeater {
                                model: card.modelData.pens
                                Rectangle { required property var modelData; width: 10; height: 26; radius: 5; color: modelData.color; border { width: 1; color: "#50808080" } }
                            }
                        }
                    }
                    Text { x: 10; y: 64; width: parent.width - 20; text: card.modelData.name; elide: Text.ElideRight; font.pixelSize: 13; color: Theme.text; textFormat: Text.PlainText }
                    WLabel { x: 10; y: 81; subtle: true; color: Theme.accent; visible: card.modelData.isDefault; text: qsTr("Default") }
                }
            }
        }
        WChoice {
            objectName: "presetAdd"
            width: 104; height: 104
            iconName: "plus"; text: qsTr("New")
            onClicked: Prefs.addPreset()
            background: Rectangle { radius: Theme.smallRadius; color: parent.hovered ? Theme.hover : "transparent"; border { width: 1; color: Theme.fieldLine } FocusRing { visible: parent.parent.visualFocus } }
        }
    }
    Rectangle { width: parent.width; height: 1; color: Theme.line }

    Flow {
        width: parent.width
        spacing: 10
        WTextField {
            objectName: "presetName"
            width: Math.min(230, page.width)
            name: qsTr("Name of the preset")
            maximumLength: 60
            text: page.preset.name ?? ""
            onEditingFinished: { Prefs.setPreset({ name: text }); text = Qt.binding(() => page.preset.name ?? "") }
        }
        WButton { objectName: "presetDefault"; iconName: "star"; text: qsTr("Make default"); enabled: !page.preset.isDefault; onClicked: Prefs.makeDefault() }
        WButton { objectName: "presetDuplicate"; iconName: "duplicate"; text: qsTr("Duplicate"); onClicked: Prefs.duplicatePreset() }
        WButton {
            objectName: "presetDelete"
            iconName: "trash"; text: qsTr("Delete")
            enabled: !page.preset.isDefault
            hint: enabled ? "" : qsTr("Choose another default preset first")
            onClicked: Prefs.removePreset()
        }
    }
    Grid {
        columns: page.wide ? 2 : 1
        columnSpacing: 36; rowSpacing: 16
        Column {
            spacing: 8
            WLabel { text: qsTr("Background"); font.weight: Font.DemiBold }
            BackgroundEditor { style: page.preset; onEdited: c => Prefs.setPreset(c) }
        }
        Column {
            width: page.wide ? page.width - 262 - 36 : page.width
            spacing: 8
            WLabel { text: qsTr("Pens"); font.weight: Font.DemiBold }
            Column {
                width: parent.width
                spacing: 2
                Repeater {
                    model: Prefs.presetPens
                    WMenuRow {
                        id: pen
                        required property int index
                        required property string name
                        required property int texture
                        required property color penColor
                        required property real thickness
                        objectName: "presetPen-" + index
                        height: 42
                        text: ""
                        Accessible.name: qsTr("Change the pen %1").arg(name)
                        onClicked: { popup.index = index; popup.toggle(pen) }
                        Rectangle { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 24; height: 24; radius: 12; color: pen.penColor; border { width: 1; color: "#40000000" } }
                        Text { x: 46; width: parent.width - 180; anchors.verticalCenter: parent.verticalCenter; text: pen.name; elide: Text.ElideRight; font.pixelSize: Theme.fontSize; color: Theme.text; textFormat: Text.PlainText }
                        WLabel {
                            subtle: true
                            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                            text: [qsTr("Normal"), qsTr("Ink"), qsTr("Pencil"), qsTr("Highlighter")][pen.texture] + ", " + pen.thickness.toFixed(pen.thickness < 10 ? 1 : 0)
                        }
                    }
                }
            }
            WButton {
                id: add
                objectName: "presetAddPen"
                iconName: "plus"; text: qsTr("Add a pen")
                enabled: Prefs.presetPens.canAdd
                hint: enabled ? "" : qsTr("A board has at most 10 pens")
                onClicked: Prefs.presetPens.add()
            }
        }
    }
    WPopup {
        id: popup
        objectName: "presetPenPopup"
        property int index: 0
        exclusive: true; above: false
        name: qsTr("Pen")
        contentItem: PenEditor {
            pens: popup.visible ? Prefs.presetPens : null
            index: popup.index
            onDone: popup.close()
            onMoved: i => popup.index = i
        }
    }
}
