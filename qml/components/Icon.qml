import QtQuick
import ".."

Image {
    property string name
    property color color: Theme.text
    property real size: Theme.icon
    width: size; height: size
    sourceSize: Qt.size(size, size)
    source: name ? "image://wbicon/" + name + "/" + color.toString().slice(-6) : ""
    Accessible.ignored: true
}
