import QtQuick
import ".."

Text {
    property bool subtle
    color: subtle ? Theme.subtle : Theme.text
    font.pixelSize: subtle ? Theme.smallFont : Theme.fontSize
    wrapMode: Text.Wrap
    textFormat: Text.PlainText
    Accessible.role: Accessible.StaticText
    Accessible.name: text
}
