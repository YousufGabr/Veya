import QtQuick
import QtQuick.Templates as T
import ".."

T.ScrollBar {
    id: s
    implicitWidth: 10; implicitHeight: 10
    padding: 2
    visible: size < 1
    contentItem: Rectangle { implicitWidth: 6; radius: 3; color: s.pressed || s.hovered ? Theme.subtle : Theme.track }
}
