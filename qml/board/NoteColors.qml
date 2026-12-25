import QtQuick
import Whiteboard.Ui
import "../components"

Row {
    id: root
    property color value
    signal picked(color value)
    readonly property var names: [qsTr("Yellow"), qsTr("Orange"), qsTr("Pink"), qsTr("Purple"), qsTr("Blue"), qsTr("Green"), qsTr("Grey"), qsTr("White")]
    spacing: 6
    Repeater {
        model: Prefs.noteColors()
        Swatch {
            required property var modelData
            required property int index
            color: modelData; name: root.names[index]
            chosen: Qt.colorEqual(modelData, root.value)
            onClicked: root.picked(modelData)
        }
    }
}
