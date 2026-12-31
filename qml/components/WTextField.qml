import QtQuick
import QtQuick.Templates as T
import ".."

T.TextField {
    id: f
    property string iconName
    property bool invalid
    property string name: placeholderText
    implicitWidth: 200; implicitHeight: Theme.field
    leftPadding: iconName ? 38 : 14; rightPadding: 14
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: Theme.fontSize
    color: Theme.text
    selectionColor: Theme.accent; selectedTextColor: Theme.accentText
    placeholderTextColor: Theme.subtle
    selectByMouse: true
    hoverEnabled: true
    Accessible.role: Accessible.EditableText
    Accessible.name: name
    background: Rectangle {
        radius: height / 2
        color: Theme.surface
        border { width: f.activeFocus || f.invalid ? 2 : 1; color: f.invalid ? Theme.danger : f.activeFocus ? Theme.accent : f.hovered ? Theme.fieldLine : Theme.line }
        Behavior on border.color { ColorAnimation { duration: Theme.fast } }
        Icon { visible: f.iconName; name: f.iconName; size: 18; color: f.activeFocus ? Theme.accent : Theme.subtle; x: 13; anchors.verticalCenter: parent.verticalCenter }
        Text {
            anchors { fill: parent; leftMargin: f.leftPadding; rightMargin: f.rightPadding }
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            visible: !f.text && !f.preeditText
            text: f.placeholderText; color: f.placeholderTextColor; font: f.font
        }
    }
}
