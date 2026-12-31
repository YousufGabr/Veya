// Asks which pages of a PDF to add, and for its password if it needs one. ask() opens it; it adds the pages itself.
import QtQuick
import QtQuick.Controls.Basic
import Whiteboard.Content

Popup {
    id: dialog
    objectName: "pdfImport"
    property string path
    property int pages
    property bool still                      // without movement; set by the board screen
    property bool locked
    property bool wasLocked
    property bool checking
    property string message
    property var waiting: []                  // files asked for while the dialog is open
    readonly property bool dark: Application.styleHints.colorScheme === Qt.ColorScheme.Dark    // as in Theme.qml
    readonly property color accent: dark ? "#6fd5af" : "#1a6a7e"
    readonly property color onAccent: dark ? "#1f113c" : "#ffffff"
    readonly property color ink: dark ? "#eef8ee" : "#1f113c"
    readonly property color subtle: dark ? "#aab6cd" : "#565b7a"
    readonly property color danger: dark ? "#ff8f96" : "#bf2f4a"
    readonly property color surface: dark ? "#21163e" : "#ffffff"
    readonly property color outline: dark ? "#6f6b9b" : "#86a3ab"
    readonly property color hover: dark ? "#2c214e" : "#eaf5f0"
    readonly property string file: path.substring(Math.max(path.lastIndexOf("/"), path.lastIndexOf("\\")) + 1)
    readonly property string range: some.checked ? field.text : ""
    readonly property var choice: Content.choosePages(range, pages)
    readonly property bool valid: !locked && choice.count > 0 && (!some.checked || field.text.trim() !== "")

    function ask(path, pages, needsPassword) {
        if (opened || visible) { waiting = waiting.concat([[path, pages, needsPassword]]); return }
        dialog.path = path
        dialog.pages = pages
        locked = wasLocked = needsPassword
        checking = false
        message = ""
        password.clear()
        field.clear()
        all.checked = true
        open()
    }
    function unlock() {
        if (checking || password.text === "") return
        checking = true
        message = ""
        Content.unlock(path, password.text)
    }
    function add() {
        if (!valid) return
        Content.addPdf(path, range, pages, wasLocked ? password.text : "")
        close()
    }
    onOpened: locked ? password.forceActiveFocus() : all.forceActiveFocus()
    onClosed: {
        password.clear()                      // never kept
        if (waiting.length === 0) return
        const next = waiting[0]
        waiting = waiting.slice(1)
        ask(next[0], next[1], next[2])
    }
    property Connections answers: Connections {
        target: Content
        function onUnlocked(path, pages) {
            if (path !== dialog.path || !dialog.checking) return
            dialog.checking = false
            dialog.pages = pages
            dialog.locked = false
            all.forceActiveFocus()
        }
        function onUnlockFailed(path, message) {
            if (path !== dialog.path || !dialog.checking) return
            dialog.checking = false
            dialog.message = message
            password.selectAll()
            password.forceActiveFocus()
        }
    }

    parent: Overlay.overlay
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
    width: Math.min(440, parent ? parent.width - 32 : 440)
    padding: 24
    modal: true; focus: true
    closePolicy: Popup.CloseOnEscape
    enter: Transition { ParallelAnimation {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: still ? 0 : 220 }
        NumberAnimation { property: "scale"; from: 0.92; to: 1; duration: still ? 0 : 300; easing.type: Easing.OutBack; easing.overshoot: 0.9 }
    } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: still ? 0 : 140 } }
    Overlay.modal: Rectangle { property bool blocksCanvas: true; color: dialog.dark ? "#a60d0620" : "#661f113c" }
    background: Rectangle {
        property bool blocksCanvas: true
        radius: 24; color: dialog.surface; border.color: dialog.dark ? "#382d5c" : "#d9e8e4"
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Add PDF")
    }

    property ButtonGroup which: ButtonGroup { buttons: [all, some] }

    component Field: TextField {
        id: f
        property bool invalid
        height: 36
        leftPadding: 10; rightPadding: 10
        font.pixelSize: 14
        color: dialog.ink
        placeholderTextColor: dialog.subtle
        selectionColor: dialog.accent; selectedTextColor: dialog.onAccent
        selectByMouse: true
        background: Rectangle {
            radius: height / 2; color: dialog.surface
            border { width: f.activeFocus || f.invalid ? 2 : 1; color: f.invalid ? dialog.danger : f.activeFocus ? dialog.accent : dialog.outline }
        }
    }
    component Choice: RadioButton {
        id: r
        font.pixelSize: 14
        padding: 4
        indicator: Rectangle {
            x: r.leftPadding; y: (r.height - height) / 2
            width: 18; height: 18; radius: 9
            color: dialog.surface
            border { width: r.checked ? 5 : 1.5; color: r.checked ? dialog.accent : dialog.outline }
            Rectangle { anchors { fill: parent; margins: -3 } radius: 12; color: "transparent"; border { width: 2; color: dialog.accent } visible: r.visualFocus }
        }
        contentItem: Text { leftPadding: 26; text: r.text; font: r.font; color: dialog.ink; verticalAlignment: Text.AlignVCenter }
    }
    component Action: Button {
        id: b
        implicitHeight: 36
        leftPadding: 16; rightPadding: 16
        font.pixelSize: 14
        contentItem: Text {
            text: b.text; font: b.font; textFormat: Text.PlainText
            color: !b.enabled ? (dialog.dark ? "#6d6892" : "#a3a9bd") : b.highlighted ? "#1f113c" : dialog.ink
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: height / 2
            gradient: b.highlighted && b.enabled ? flow : null
            Gradient {
                id: flow
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: b.down ? "#5cc39d" : b.hovered ? "#8be0c1" : "#6fd5af" }
                GradientStop { position: 1; color: b.down ? "#2c9ea6" : b.hovered ? "#5cc2c8" : "#3cb0b7" }
            }
            color: !b.enabled ? dialog.hover : b.down ? (dialog.dark ? "#392d62" : "#d8ebe5") : b.hovered ? dialog.hover : dialog.surface
            border { width: b.highlighted || !b.enabled ? 0 : 1; color: dialog.outline }
            Rectangle { anchors { fill: parent; margins: -3 } radius: height / 2; color: "transparent"; border { width: 2; color: dialog.accent } visible: b.visualFocus }
        }
    }

    contentItem: Column {
        spacing: 14
        Text {
            width: parent.width
            text: qsTr("Add PDF"); font { pixelSize: 18; weight: Font.DemiBold } color: dialog.ink
            Accessible.role: Accessible.Heading
        }
        Text {
            width: parent.width
            text: dialog.locked ? dialog.file : dialog.pages === 1 ? qsTr("%1, 1 page").arg(dialog.file) : qsTr("%1, %2 pages").arg(dialog.file).arg(dialog.pages)
            textFormat: Text.PlainText
            font.pixelSize: 14; color: dialog.subtle
            wrapMode: Text.WrapAnywhere; maximumLineCount: 3; elide: Text.ElideRight
        }
        Column {
            width: parent.width; spacing: 8
            visible: dialog.locked
            Text { width: parent.width; text: qsTr("This file is protected. Enter its password to open it."); font.pixelSize: 14; color: dialog.ink; wrapMode: Text.Wrap }
            Field {
                id: password
                objectName: "password"
                width: parent.width
                echoMode: TextInput.Password
                placeholderText: qsTr("Password")
                Accessible.name: placeholderText
                invalid: dialog.message !== ""
                onAccepted: dialog.unlock()
            }
        }
        Column {
            width: parent.width; spacing: 4
            visible: !dialog.locked
            Choice { id: all; objectName: "all"; checked: true; text: dialog.pages === 1 ? qsTr("The page") : qsTr("All pages"); Keys.onReturnPressed: dialog.add() }
            Row {
                width: parent.width; spacing: 8
                visible: dialog.pages > 1
                Choice { id: some; objectName: "some"; text: qsTr("Pages"); anchors.verticalCenter: parent.verticalCenter; onClicked: field.forceActiveFocus() }
                Field {
                    id: field
                    objectName: "range"
                    width: parent.width - some.width - 8
                    placeholderText: "1-3, 7"
                    Accessible.name: qsTr("Pages")
                    invalid: some.checked && text.trim() !== "" && dialog.choice.error !== ""
                    onTextEdited: some.checked = true
                    onAccepted: dialog.add()
                }
            }
        }
        Text {
            width: parent.width
            readonly property string error: dialog.message !== "" ? dialog.message : dialog.locked || (some.checked && field.text.trim() === "") ? "" : dialog.choice.error
            visible: error !== ""
            text: error
            font.pixelSize: 14; color: dialog.danger; wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        Text {
            width: parent.width
            visible: dialog.wasLocked
            text: qsTr("The password is not stored. The board gets a copy of the PDF that opens without it.")
            font.pixelSize: 13; color: dialog.subtle; wrapMode: Text.Wrap
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            topPadding: 6
            Action { objectName: "cancel"; text: qsTr("Cancel"); onClicked: dialog.close(); Keys.onReturnPressed: click() }
            Action {
                objectName: "accept"
                highlighted: true
                text: dialog.locked ? qsTr("Open") : dialog.choice.count > 1 ? qsTr("Add %1 pages").arg(dialog.choice.count) : qsTr("Add page")
                enabled: dialog.locked ? password.text !== "" && !dialog.checking : dialog.valid
                Keys.onReturnPressed: click()
                onClicked: dialog.locked ? dialog.unlock() : dialog.add()
            }
        }
    }
}
