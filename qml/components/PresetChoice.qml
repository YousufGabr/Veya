import QtQuick
import Whiteboard.Ui
import ".."

// Chooses one preset of a kind for a board. Long lists scroll.
Column {
    id: root
    property var presets                  // a PresetList
    property string prefix                // of the object names
    property string title
    property int chosen: -1               // set by the user of this, after "picked"; -1: none
    signal picked(int index)
    function reveal() { if (chosen >= 0) list.positionViewAtIndex(chosen, ListView.Contain) }
    width: parent ? parent.width : 0
    spacing: 4
    WLabel { x: 4; text: root.title; font.weight: Font.DemiBold }
    ListView {
        id: list
        width: parent.width
        height: Math.min(contentHeight, 4.5 * Theme.field)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        model: root.presets.all
        Accessible.role: Accessible.List
        Accessible.name: root.title
        delegate: WMenuRow {
            id: row
            required property var modelData
            required property int index
            readonly property bool isChosen: root.chosen === index
            objectName: root.prefix + "-" + index
            width: list.width
            implicitHeight: Theme.field
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.isDefault ? qsTr("%1, default preset").arg(modelData.name) : modelData.name
            Accessible.checkable: true
            Accessible.checked: isChosen
            onClicked: root.picked(index)
            onActiveFocusChanged: if (activeFocus) list.positionViewAtIndex(index, ListView.Contain)
            Rectangle { z: -1; anchors.fill: parent; radius: Theme.smallRadius; color: Theme.accentSoft; opacity: row.isChosen ? 1 : 0; Behavior on opacity { NumberAnimation { duration: Theme.fast } } }
            Icon { visible: row.isChosen; name: "check"; size: 16; color: Theme.accent; x: 10; anchors.verticalCenter: parent.verticalCenter }
            Text {
                x: 34; width: parent.width - x - (standard.visible ? standard.width + 24 : 12)
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.name
                elide: Text.ElideRight
                color: Theme.text
                font.pixelSize: Theme.fontSize
                textFormat: Text.PlainText
            }
            WLabel {
                id: standard
                visible: row.modelData.isDefault
                subtle: true
                text: qsTr("Default")
                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            }
        }
    }
}
