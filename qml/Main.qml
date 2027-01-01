import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import "components"
import "home"

T.ApplicationWindow {
    id: window
    property bool intro: false            // set by main.cpp: play the opening animation, if the settings allow it
    x: App.windowPlace.x; y: App.windowPlace.y; width: App.windowPlace.width; height: App.windowPlace.height
    minimumWidth: 720; minimumHeight: 480
    visible: true
    color: Theme.page
    title: Board.isOpen ? Board.title + " – " + App.name : App.name
    font.pixelSize: Theme.fontSize
    readonly property color captionColor: App.screen === "board" ? Theme.surface : Theme.page
    onCaptionColorChanged: App.tintTitleBar(captionColor, Theme.text)
    Component.onCompleted: { App.attachWindow(window); App.tintTitleBar(captionColor, Theme.text); home.forceActiveFocus(); if (!opening.active) intro = false }
    onClosing: close => { close.accepted = App.mayClose() }
    Connections {
        target: App
        function onCloseWindow() { window.close() }
        function onBoardLeaves() { fade.stop(); last.opacity = 1; last.scale = 1; last.shown = true; last.scheduleUpdate() }
        function onScreenChanged() {
            if (App.screen !== "board") backdrop.stir()
            if (last.shown) fade.restart()
            if (App.screen !== "home") return
            home.enter()
            home.forceActiveFocus()
        }
    }

    // Below the others, so that they fade away over it.
    Loader {
        id: boardLoader
        objectName: "boardLoader"
        anchors.fill: parent
        active: App.screen === "board"
        source: "board/BoardScreen.qml"
        focus: active
    }
    Screen {
        anchors.fill: parent
        shown: App.screen !== "board"
        away: 1
        Aurora { id: backdrop; anchors.fill: parent; property bool blocksCanvas: App.screen !== "board" }
    }
    Screen {
        anchors.fill: parent
        whole: true
        shown: App.screen === "home"
        focus: shown
        HomeScreen {
            id: home
            objectName: "home"
            anchors.fill: parent
            focus: true
            onStirred: backdrop.stir()
        }
    }
    Screen {
        id: settingsScreen
        anchors.fill: parent
        shown: App.screen === "settings"
        away: 0.97
        focus: shown
        Loader {
            id: settings
            anchors.fill: parent
            active: settingsScreen.present
            source: "settings/SettingsScreen.qml"
            focus: true
            onLoaded: item.forceActiveFocus()
        }
    }
    // The board that was left, fading away over the start screen. One picture that is used again each time.
    ShaderEffectSource {
        id: last
        property bool shown
        z: 3
        width: parent.width; height: parent.height
        sourceItem: boardLoader
        live: false
        visible: shown
        Accessible.ignored: true
        ParallelAnimation {
            id: fade
            NumberAnimation { target: last; property: "opacity"; from: 1; to: 0; duration: Theme.slow; easing.type: Easing.OutCubic }
            NumberAnimation { target: last; property: "scale"; from: 1; to: 0.96; duration: Theme.slow; easing.type: Easing.OutCubic }
            onFinished: last.shown = false
        }
    }
    MessageBar {
        z: 10
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: App.screen === "board" ? 84 : 24 }
    }
    Loader {
        id: opening
        objectName: "intro"
        z: 9
        anchors.fill: parent
        active: window.intro && Prefs.startupAnimation && !App.reducedMotion
        source: "Intro.qml"
        focus: active
        onLoaded: { item.home = home; item.forceActiveFocus() }
        Connections {
            target: opening.item
            ignoreUnknownSignals: true
            function onFinished() { window.intro = false; if (App.screen === "home") home.forceActiveFocus() }
        }
    }
    FilePicker { id: files }
    ProblemDialog { files: files }
    CopyConflictDialog {}
    UpdateDialog {}
}
