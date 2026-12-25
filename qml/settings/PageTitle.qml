import QtQuick
import ".."

Text {
    width: parent ? parent.width : implicitWidth
    color: Theme.text; bottomPadding: 8
    font { pixelSize: 20; weight: Font.DemiBold }
    Accessible.role: Accessible.Heading
    Accessible.name: text
}
