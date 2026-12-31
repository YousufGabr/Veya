import QtQuick
import ".."

// A row of choices: options is a list of { value, text, icon }. The mark glides to the chosen one.
Rectangle {
    id: root
    property var options: []
    property var value
    property string name
    signal chosen(var value)
    readonly property int current: { for (let i = 0; i < options.length; ++i) if (options[i].value === value) return i; return -1 }
    implicitHeight: Theme.field
    implicitWidth: options.length * 72
    radius: height / 2
    color: Theme.hover
    border { width: 1; color: Theme.line }
    Accessible.role: Accessible.Grouping
    Accessible.name: name
    Rectangle {
        property real place: Math.max(0, root.current)
        Behavior on place { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        visible: root.current >= 0
        x: 3 + place * width; y: 3
        width: root.options.length ? (root.width - 6) / root.options.length : 0; height: root.height - 6
        radius: height / 2
        color: Theme.accentSoft
        border { width: 1; color: Theme.accent }
    }
    Row {
        anchors { fill: parent; margins: 3 }
        Repeater {
            model: root.options
            WChoice {
                required property var modelData
                width: parent.width / root.options.length; height: parent.height
                inRow: true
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
