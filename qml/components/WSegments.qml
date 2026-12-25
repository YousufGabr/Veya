import QtQuick
import ".."

// A row of choices: options is a list of { value, text, icon }.
Rectangle {
    id: root
    property var options: []
    property var value
    property string name
    signal chosen(var value)
    implicitHeight: Theme.field
    implicitWidth: options.length * 72
    radius: Theme.smallRadius
    color: Theme.hover
    border { width: 1; color: Theme.line }
    Accessible.role: Accessible.Grouping
    Accessible.name: name
    Row {
        anchors { fill: parent; margins: 3 }
        Repeater {
            model: root.options
            WChoice {
                required property var modelData
                width: parent.width / root.options.length; height: parent.height
                text: modelData.text ?? ""
                iconName: modelData.icon ?? ""
                hint: modelData.hint ?? ""
                checked: root.value === modelData.value
                Accessible.name: (root.name ? root.name + ": " : "") + (hint || text)
                onClicked: root.chosen(modelData.value)
            }
        }
    }
}
