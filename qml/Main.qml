import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import "components"
import "home"

T.ApplicationWindow {
    id: window
    x: App.windowPlace.x; y: App.windowPlace.y; width: App.windowPlace.width; height: App.windowPlace.height
    minimumWidth: 720; minimumHeight: 480
    visible: true
    color: Theme.page
    title: Board.isOpen ? Board.title + " – " + App.name : App.name
    font.pixelSize: Theme.fontSize
    Component.onCompleted: { App.attachWindow(window); home.forceActiveFocus() }
    onClosing: close => { close.accepted = App.mayClose() }
    Connections {
        target: App
        function onCloseWindow() { window.close() }
        function onScreenChanged() { if (App.screen === "home") home.forceActiveFocus() }
    }

    HomeScreen {
        id: home
        objectName: "home"
        anchors.fill: parent
        focus: true
        visible: App.screen === "home"
    }
    Loader {
        objectName: "boardLoader"
        anchors.fill: parent
        active: App.screen === "board"
        source: "board/BoardScreen.qml"
        focus: active
    }
    Loader {
        id: settings
        anchors.fill: parent
        active: App.screen === "settings"
        source: "settings/SettingsScreen.qml"
        focus: active
        onLoaded: item.forceActiveFocus()
    }
    MessageBar {
        z: 10
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: App.screen === "board" ? 84 : 24 }
    }
    FilePicker { id: files }
    ProblemDialog { files: files }
    CopyConflictDialog {}
}
