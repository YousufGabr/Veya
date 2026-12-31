import QtQuick
import ".."

// The logo, without its name.
Image {
    width: Math.round(height * 1272 / 1108)
    sourceSize: Qt.size(width, height)
    source: Theme.dark ? "qrc:/wb/ui/brand/veya-mark-dark.svg" : "qrc:/wb/ui/brand/veya-mark.svg"
    Accessible.ignored: true
}
