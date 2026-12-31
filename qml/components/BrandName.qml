import QtQuick
import ".."

// The name of the app: the logo is its first letter, "eya" stands beside it. Intro.qml draws it with the same measures.
Item {
    id: root
    property alias mark: mark
    readonly property real unit: height / 1108      // the logo is 1272 x 1108 of these
    width: 3012 * unit
    Accessible.role: Accessible.Heading
    Accessible.name: "Veya"
    BrandMark { id: mark; height: root.height }
    Image {
        x: 572 * root.unit; y: 90.7 * root.unit
        width: 2474 * root.unit; height: 1032 * root.unit
        sourceSize: Qt.size(width, height)
        source: "image://wbicon/veya-eya/" + String(Theme.text).slice(-6)
        Accessible.ignored: true
    }
}
