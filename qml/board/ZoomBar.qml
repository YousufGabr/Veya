import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

Panel {
    width: row.width + 8; height: 44
    Row {
        id: row
        x: 4; y: 4
        WIconButton { objectName: "zoomOut"; width: 36; height: 36; iconName: "minus"; hint: qsTr("Zoom out"); shortcut: App.shortcut("zoomOut"); onClicked: Board.zoomBy(0.8) }
        WIconButton {
            objectName: "zoomReset"
            width: 56; height: 36
            hint: qsTr("Zoom to 100%"); shortcut: App.shortcut("zoom100")
            Accessible.name: qsTr("Zoom %1%, press for 100%").arg(Math.round(Board.zoom * 100))
            onClicked: Board.resetZoom()
            WLabel { anchors.centerIn: parent; text: Math.round(Board.zoom * 100) + "%"; font.pixelSize: 13; Accessible.ignored: true }
        }
        WIconButton { objectName: "zoomIn"; width: 36; height: 36; iconName: "plus"; hint: qsTr("Zoom in"); shortcut: App.shortcut("zoomIn"); onClicked: Board.zoomBy(1.25) }
        WIconButton { objectName: "fit"; width: 36; height: 36; iconName: "fit"; hint: qsTr("Show everything"); onClicked: Board.fit() }
    }
}
