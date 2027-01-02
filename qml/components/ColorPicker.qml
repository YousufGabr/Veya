import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."

// "picked" comes once per choice; dragging in the field reports when released.
Column {
    id: root
    property color value: "black"
    property var colors: Prefs.defaultColors()
    readonly property var names: colors.length === 16
        ? [qsTr("Black"), qsTr("Dark grey"), qsTr("Grey"), qsTr("White"), qsTr("Red"), qsTr("Orange"), qsTr("Amber"), qsTr("Yellow"),
           qsTr("Green"), qsTr("Lime"), qsTr("Teal"), qsTr("Sky blue"), qsTr("Blue"), qsTr("Purple"), qsTr("Pink"), qsTr("Brown")] : []
    signal picked(color value)

    property real hue: 0
    property real sat: 0
    property real val: 0
    property bool dragging: false
    property bool used: false
    property color lastUsed: "black"
    readonly property color current: dragging ? Qt.hsva(hue, sat, val, 1) : value

    function same(a, b) { return Qt.colorEqual(a, b) }
    function hex(c) { return String(c).toUpperCase().slice(-6) }
    function read() {
        if (dragging || same(Qt.hsva(hue, sat, val, 1), value)) return
        if (value.hsvSaturation > 0 && value.hsvValue > 0) hue = Math.max(0, value.hsvHue)
        sat = value.hsvSaturation
        val = value.hsvValue
    }
    function pick(c) { used = true; lastUsed = c; picked(c) }
    function remember() { if (used) { used = false; Prefs.useColor(lastUsed) } }
    function leaveHex() {
        if (!hexField.activeFocus) return
        hexField.dirty = false
        hexField.focus = false
        hexField.show()
    }
    onValueChanged: read()
    Component.onCompleted: read()
    onVisibleChanged: if (!visible) remember()
    Component.onDestruction: remember()

    width: 262
    spacing: 9
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Color")

    Grid {
        columns: 8; columnSpacing: 5; rowSpacing: 4
        Repeater {
            model: root.colors
            Swatch {
                required property var modelData
                required property int index
                color: modelData
                name: root.names[index] ?? String(modelData).toUpperCase()
                chosen: root.same(modelData, root.current)
                onClicked: { root.leaveHex(); root.pick(modelData) }
            }
        }
    }
    Column {
        spacing: 3
        visible: Prefs.recentColors.length > 0
        WLabel { subtle: true; text: qsTr("Recently used") }
        Row {
            spacing: 5
            Repeater {
                model: Prefs.recentColors
                Swatch {
                    required property var modelData
                    color: modelData
                    chosen: root.same(modelData, root.current)
                    onClicked: { root.leaveHex(); root.pick(modelData) }
                }
            }
        }
    }
    // Saturation from left to right, brightness from bottom to top.
    Rectangle {
        id: field
        objectName: "colorField"
        width: parent.width; height: 96; radius: Theme.smallRadius
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "white" }
            GradientStop { position: 1; color: Qt.hsva(root.hue, 1, 1, 1) }
        }
        activeFocusOnTab: true
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Saturation and brightness, use the arrow keys")
        Accessible.focusable: true
        Rectangle {
            anchors.fill: parent; radius: Theme.smallRadius
            gradient: Gradient {
                GradientStop { position: 0; color: "#00000000" }
                GradientStop { position: 1; color: "#ff000000" }
            }
            border { width: 1; color: "#30000000" }
        }
        Rectangle {
            x: root.sat * field.width - 8; y: (1 - root.val) * field.height - 8
            width: 16; height: 16; radius: 8
            color: Qt.hsva(root.hue, root.sat, root.val, 1)
            border { width: 2; color: "white" }
            Rectangle { anchors { fill: parent; margins: -1 } radius: 9; color: "transparent"; border { width: 1; color: "#80000000" } }
        }
        function at(m) {
            root.sat = Math.max(0, Math.min(1, m.x / width))
            root.val = 1 - Math.max(0, Math.min(1, m.y / height))
        }
        MouseArea {
            anchors.fill: parent
            preventStealing: true
            onPressed: m => { root.leaveHex(); root.dragging = true; field.at(m) }
            onPositionChanged: m => field.at(m)
            onReleased: { root.pick(root.current); root.dragging = false }
            onCanceled: { root.dragging = false; root.read() }
        }
        Keys.onPressed: e => {
            const step = 0.04
            if (e.key === Qt.Key_Left) root.sat = Math.max(0, root.sat - step)
            else if (e.key === Qt.Key_Right) root.sat = Math.min(1, root.sat + step)
            else if (e.key === Qt.Key_Up) root.val = Math.min(1, root.val + step)
            else if (e.key === Qt.Key_Down) root.val = Math.max(0, root.val - step)
            else return
            e.accepted = true
            root.pick(Qt.hsva(root.hue, root.sat, root.val, 1))
        }
        FocusRing { visible: field.activeFocus }
    }
    T.Slider {
        id: hueSlider
        objectName: "hueSlider"
        width: parent.width; height: 18
        from: 0; to: 0.999
        value: root.hue
        focusPolicy: Qt.TabFocus
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Hue")
        onMoved: { if (!pressed) root.leaveHex(); root.hue = value; if (!pressed) commit() }
        onPressedChanged: if (pressed) { root.leaveHex(); root.dragging = true } else { commit(); root.dragging = false }
        // A grey has no hue, so choosing one makes it colorful.
        function commit() {
            if (root.sat < 0.05) root.sat = 1
            if (root.val < 0.05) root.val = 1
            root.pick(Qt.hsva(root.hue, root.sat, root.val, 1))
        }
        background: Rectangle {
            y: 3; width: parent.width; height: 12; radius: 6
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#ff0000" }
                GradientStop { position: 0.167; color: "#ffff00" }
                GradientStop { position: 0.333; color: "#00ff00" }
                GradientStop { position: 0.5; color: "#00ffff" }
                GradientStop { position: 0.667; color: "#0000ff" }
                GradientStop { position: 0.833; color: "#ff00ff" }
                GradientStop { position: 1; color: "#ff0000" }
            }
        }
        handle: Rectangle {
            x: hueSlider.visualPosition * (hueSlider.width - 18)
            width: 18; height: 18; radius: 9
            color: Qt.hsva(root.hue, 1, 1, 1)
            border { width: 3; color: "white" }
            Rectangle { anchors.fill: parent; radius: 9; color: "transparent"; border { width: 1; color: "#80000000" } }
            FocusRing { visible: hueSlider.visualFocus }
        }
    }
    Row {
        spacing: 8
        Rectangle {
            width: Theme.field; height: Theme.field; radius: Theme.smallRadius
            color: root.current
            border { width: 1; color: Theme.fieldLine }
        }
        WTextField {
            id: hexField
            objectName: "hexField"
            width: 262 - 2 * (Theme.field + 8)
            name: qsTr("Hex code")
            maximumLength: 9
            invalid: activeFocus && !Prefs.parseColor(text).valid
            property bool dirty: false
            property bool committing: false
            // What is being typed stays as it is until it is finished; six digits take effect at once.
            readonly property string code: "#" + root.hex(root.current)
            function show() { dirty = false; text = code }
            onCodeChanged: if (!committing && (!activeFocus || !dirty)) show()
            Component.onCompleted: show()
            function enter() {
                if (!dirty) return
                dirty = false
                const c = Prefs.parseColor(text)
                if (c.valid && !root.same(c, root.value)) {
                    committing = true
                    root.pick(c)
                    committing = false
                }
            }
            onTextEdited: {
                dirty = true
                if (text.replace("#", "").length === 6) enter()
            }
            onEditingFinished: { enter(); show() }
            onActiveFocusChanged: if (activeFocus) { dirty = false; selectAll() } else show()
        }
        WIconButton {
            width: Theme.field; height: Theme.field
            iconName: "duplicate"
            hint: qsTr("Copy the hex code")
            onClicked: { hexField.selectAll(); hexField.copy(); hexField.deselect() }
        }
    }
}
