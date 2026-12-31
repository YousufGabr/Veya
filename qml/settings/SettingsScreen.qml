import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

FocusScope {
    id: screen
    property int page: App.settingsPage
    readonly property var pages: [
        { icon: "sliders", text: qsTr("General"), file: "GeneralPage.qml" },
        { icon: "star", text: qsTr("Presets"), file: "PresetsPage.qml" },
        { icon: "tablet", text: qsTr("Mouse and tablet"), file: "DevicesPage.qml" },
        { icon: "export", text: qsTr("Export"), file: "ExportPage.qml" },
        { icon: "info", text: qsTr("About"), file: "AboutPage.qml" },
        { icon: "user", text: qsTr("Account"), file: "AccountPage.qml" }]
    Connections {
        target: App
        function onSettingsPageChanged() { screen.page = App.settingsPage }
    }
    Reveal { id: turn }                   // for the page that comes
    onPageChanged: turn.enter()
    Keys.onEscapePressed: App.showHome()
    Row {
        id: header
        x: 20; y: 24; height: 40; spacing: 6
        WIconButton { objectName: "settingsBack"; iconName: "back"; hint: qsTr("Back"); onClicked: App.showHome() }
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Settings"); color: Theme.text; font { pixelSize: Theme.pageFont; weight: Font.DemiBold } Accessible.role: Accessible.Heading; Accessible.name: text }
    }
    Rectangle {                           // glides to the chosen page
        property real place: screen.page
        Behavior on place { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        x: nav.x; y: nav.y + place * 44
        width: nav.width; height: 40; radius: 20
        color: Theme.accentSoft
        border { width: 1; color: Theme.accent }
    }
    Column {
        id: nav
        anchors { left: parent.left; top: header.bottom; leftMargin: 20; topMargin: 20 }
        width: 190
        spacing: 4
        Accessible.role: Accessible.PageTabList
        Accessible.name: qsTr("Settings")
        Repeater {
            model: screen.pages
            WMenuRow {
                id: entry
                required property var modelData
                required property int index
                objectName: "page-" + index
                height: 40
                iconName: modelData.icon; text: modelData.text
                Accessible.role: Accessible.PageTab
                Accessible.checkable: true
                Accessible.checked: screen.page === index
                onClicked: screen.page = index
                plain: screen.page === entry.index
                rounding: 20
            }
        }
    }
    Rectangle {
        anchors { left: nav.right; right: parent.right; top: header.bottom; bottom: parent.bottom; leftMargin: 20; rightMargin: 24; topMargin: 20; bottomMargin: 24 }
        radius: Theme.radius
        color: Theme.surface
        border { width: 1; color: Theme.line }
        Flickable {
            id: flick
            anchors { fill: parent; margins: 1 }
            clip: true
            contentHeight: loader.height + 48
            boundsBehavior: Flickable.StopAtBounds
            Loader {
                id: loader
                x: 28; y: 24
                width: Math.min(720, flick.width - 56)
                opacity: turn.part(0)
                transform: Translate { y: (1 - turn.part(0)) * 16 }
                source: screen.pages[screen.page].file
                onLoaded: flick.contentY = 0
            }
            WScrollBar { orientation: Qt.Vertical; parent: flick; anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: 2 } size: flick.visibleArea.heightRatio; position: flick.visibleArea.yPosition; onPositionChanged: if (pressed) flick.contentY = position * flick.contentHeight }
        }
    }
}
