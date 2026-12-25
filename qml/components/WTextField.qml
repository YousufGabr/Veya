import QtQuick
import QtQuick.Templates as T
import ".."

T.TextField {
    id: f
    property string iconName
    property bool invalid
    property string name: placeholderText
    implicitWidth: 200; implicitHeight: Theme.field
    leftPadding: iconName ? 36 : 10; rightPadding: 10
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: Theme.fontSize
    color: Theme.text
    selectionColor: Theme.accent; selectedTextColor: Theme.accentText
    placeholderTextColor: Theme.subtle
    selectByMouse: true
    Accessible.role: Accessible.EditableText
    Accessible.name: name
    background: Rectangle {
        radius: Theme.smallRadius
        color: Theme.surface
        border { width: f.activeFocus || f.invalid ? 2 : 1; color: f.invalid ? Theme.danger : f.activeFocus ? Theme.accent : Theme.fieldLine }
        Icon { visible: f.iconName; name: f.iconName; size: 18; color: Theme.subtle; x: 10; anchors.verticalCenter: parent.verticalCenter }
        Text {
            anchors { fill: parent; leftMargin: f.leftPadding; rightMargin: f.rightPadding }
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            visible: !f.text && !f.preeditText
            text: f.placeholderText; color: f.placeholderTextColor; font: f.font
        }
    }
}
