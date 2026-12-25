import QtQuick
import ".."

Image {
    property int texture: 0
    property color penColor: "black"
    width: 28; height: 48
    sourceSize: Qt.size(28, 48)
    source: "image://wbicon/pen-" + texture + "/" + String(penColor).slice(-6)
    Accessible.ignored: true
}
