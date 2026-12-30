import QtQuick
import Whiteboard.Ui
import ".."

// Color, pattern, and the spacing and opacity of the pattern, of a board or background preset. "edited" reports what changed.
Column {
    id: root
    property var style: ({})
    signal edited(var change)
    spacing: 12
    width: 262
    ColorPicker {
        objectName: "backgroundColor"
        colors: Prefs.backgroundColors()
        value: root.style.background ?? "white"
        onPicked: c => root.edited({ background: c })
    }
    WSegments {
        objectName: "pattern"
        width: parent.width
        name: qsTr("Pattern")
        options: [{ value: 0, text: qsTr("None") }, { value: 1, text: qsTr("Dots") }, { value: 2, text: qsTr("Grid") }, { value: 3, text: qsTr("Lines") }]
        value: root.style.pattern ?? 0
        onChosen: v => root.edited({ pattern: v })
    }
    Column {
        width: parent.width
        spacing: 2
        opacity: (root.style.pattern ?? 0) === 0 ? 0.45 : 1
        Item {
            width: parent.width; height: 18
            WLabel { text: qsTr("Spacing") }
            WLabel { anchors.right: parent.right; subtle: true; text: Math.round(spacing.value) }
        }
        WSlider {
            id: spacing
            objectName: "spacing"
            width: parent.width
            name: qsTr("Spacing")
            enabled: (root.style.pattern ?? 0) !== 0
            from: 12; to: 100; stepSize: 1
            value: root.style.spacing ?? 32
            onSettled: v => { root.edited({ spacing: v }); value = Qt.binding(() => root.style.spacing ?? 32) }
        }
        Item {
            width: parent.width; height: 18
            WLabel { text: qsTr("Opacity") }
            WLabel { anchors.right: parent.right; subtle: true; text: qsTr("%1%").arg(Math.round(strength.value)) }
        }
        WSlider {
            id: strength
            objectName: "patternOpacity"
            width: parent.width
            name: qsTr("Opacity")
            enabled: (root.style.pattern ?? 0) !== 0
            from: 2; to: 100; stepSize: 1
            value: (root.style.opacity ?? 0.16) * 100
            onSettled: v => { root.edited({ opacity: v / 100 }); value = Qt.binding(() => (root.style.opacity ?? 0.16) * 100) }
        }
    }
}
