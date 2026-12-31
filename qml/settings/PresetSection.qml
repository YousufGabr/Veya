import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

// One kind of preset: a card for each, its name, and what can be done with it. The editor comes below.
Column {
    id: section
    property var presets                  // a PresetList
    property string prefix                // of the object names
    property string title
    property Component sample             // drawn on a card; "preset" is the preset of the card
    default property alias editor: below.data
    spacing: 12

    WLabel { text: section.title; font { pixelSize: Theme.titleFont; weight: Font.DemiBold } Accessible.role: Accessible.Heading }
    Flow {
        width: parent.width
        spacing: 10
        Repeater {
            model: section.presets.all
            WChoice {
                id: card
                required property var modelData
                required property int index
                objectName: section.prefix + "Card-" + index
                width: 104; height: 96
                checked: section.presets.index === index
                Accessible.name: modelData.isDefault ? qsTr("%1, default preset").arg(modelData.name) : modelData.name
                onClicked: section.presets.index = index
                background: Rectangle {
                    radius: Theme.smallRadius
                    color: Theme.surface
                    border { width: card.checked ? 2 : 1; color: card.checked || card.hovered ? Theme.accent : Theme.line }
                    Behavior on border.color { ColorAnimation { duration: Theme.fast } }
                    FocusRing { visible: card.visualFocus }
                }
                contentItem: Item {
                    Loader {
                        property var preset: card.modelData
                        x: 8; y: 8; width: parent.width - 16; height: 44
                        sourceComponent: section.sample
                    }
                    Text { x: 10; y: 56; width: parent.width - 20; text: card.modelData.name; elide: Text.ElideRight; font.pixelSize: 13; color: Theme.text; textFormat: Text.PlainText }
                    WLabel { x: 10; y: 73; subtle: true; color: Theme.accent; visible: card.modelData.isDefault; text: qsTr("Default") }
                }
            }
        }
        WChoice {
            objectName: section.prefix + "Add"
            width: 104; height: 96
            iconName: "plus"; text: qsTr("New")
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("%1: new preset").arg(section.title)
            onClicked: section.presets.add()
            background: Rectangle { radius: Theme.smallRadius; color: parent.hovered ? Theme.hover : "transparent"; border { width: 1; color: Theme.fieldLine } FocusRing { visible: parent.parent.visualFocus } }
        }
    }
    WTextField {
        objectName: section.prefix + "Name"
        width: Math.min(262, section.width)
        name: qsTr("Name of the preset")
        maximumLength: 60
        text: section.presets.current.name ?? ""
        onEditingFinished: { section.presets.rename(text); text = Qt.binding(() => section.presets.current.name ?? "") }
    }
    Flow {
        width: parent.width
        spacing: Theme.gap
        WButton { objectName: section.prefix + "Default"; text: qsTr("Make default"); enabled: !section.presets.current.isDefault; onClicked: section.presets.makeDefault() }
        WButton { objectName: section.prefix + "Duplicate"; text: qsTr("Duplicate"); onClicked: section.presets.duplicate() }
        WButton {
            objectName: section.prefix + "Delete"
            text: qsTr("Delete")
            enabled: !section.presets.current.isDefault
            hint: enabled ? "" : qsTr("Choose another default preset first")
            onClicked: section.presets.remove()
        }
    }
    Column { id: below; width: parent.width; spacing: 8 }
}
