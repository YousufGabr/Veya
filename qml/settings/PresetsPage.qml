import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

// Backgrounds and sets of pens, chosen independently of each other for a new board.
Column {
    id: page
    spacing: 14
    readonly property bool wide: width >= 620
    readonly property real half: wide ? Math.floor((width - 36) / 2) : width
    PageTitle { text: qsTr("Presets"); bottomPadding: 0 }
    WLabel { width: parent.width; subtle: true; text: qsTr("A new board starts with a background and a set of pens. Changing a preset later leaves existing boards as they are.") }

    Grid {
        columns: page.wide ? 2 : 1
        columnSpacing: 36; rowSpacing: 28
        PresetSection {
            width: page.half
            prefix: "background"
            title: qsTr("Backgrounds")
            presets: Prefs.backgroundPresets
            sample: Rectangle {
                radius: 7
                color: preset.background
                border { width: 1; color: Theme.line }
                WLabel {
                    anchors.centerIn: parent
                    subtle: true
                    color: parent.color.hslLightness > 0.5 ? "#5b6470" : "#d5dae1"
                    text: ["", qsTr("Dots"), qsTr("Grid"), qsTr("Lines")][preset.pattern]
                }
            }
            BackgroundEditor { style: Prefs.backgroundPresets.current; onEdited: c => Prefs.setBackground(c) }
        }
        PresetSection {
            width: page.half
            prefix: "penSet"
            title: qsTr("Pens")
            presets: Prefs.penPresets
            sample: Rectangle {
                radius: 7
                color: Theme.page
                border { width: 1; color: Theme.line }
                Row {
                    anchors.centerIn: parent
                    spacing: 2
                    Repeater {
                        model: preset.pens
                        Rectangle { required property var modelData; width: 6; height: 26; radius: 3; color: modelData.color; border { width: 1; color: "#50808080" } }
                    }
                }
            }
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
                        Rectangle { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 24; height: 24; radius: 12; color: pen.penColor; border { width: 1; color: Theme.edge } }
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
