import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

Column {
    id: page
    property string shown: "notices"
    spacing: 12
    PageTitle { text: qsTr("About"); bottomPadding: 0 }
    BrandMark { height: 72 }
    WLabel { text: qsTr("%1, version %2").arg(App.name).arg(App.version); font.weight: Font.DemiBold }
    WLabel { width: parent.width; text: qsTr("Free software under the GNU General Public License, version 3. You may use, change and share it under the terms of that licence. It comes without any warranty.") }
    WSegments {
        width: Math.min(360, parent.width)
        name: qsTr("Text")
        options: [{ value: "notices", text: qsTr("Used software") }, { value: "licence", text: qsTr("GPL version 3") }]
        value: page.shown
        onChosen: v => page.shown = v
    }
    Rectangle {
        width: parent.width; height: 300; radius: Theme.smallRadius
        color: Theme.page
        border { width: list.activeFocus ? 2 : 1; color: list.activeFocus ? Theme.accent : Theme.line }
        // One entry per paragraph, so that only the visible part of a long text is laid out.
        ListView {
            id: list
            objectName: "licenceText"
            anchors { fill: parent; margins: 12 }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Licence text")
            model: (page.shown === "licence" ? App.licence() : App.notices()).split(/\r?\n\s*\r?\n/)
            onModelChanged: positionViewAtBeginning()
            Keys.onUpPressed: flick(0, 700)
            Keys.onDownPressed: flick(0, -700)
            delegate: WLabel {
                required property string modelData
                width: list.width - 14; bottomPadding: 10
                font.pixelSize: Theme.smallFont
                text: modelData
            }
            WScrollBar { orientation: Qt.Vertical; parent: list; anchors { right: parent.right; top: parent.top; bottom: parent.bottom; rightMargin: -8 } size: list.visibleArea.heightRatio; position: list.visibleArea.yPosition; onPositionChanged: if (pressed) list.contentY = position * list.contentHeight + list.originY }
        }
    }
}
