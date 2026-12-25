pragma Singleton
import QtQuick
import Whiteboard.Ui

// All colors, sizes and durations.
QtObject {
    readonly property color accent: "#2a63d6"
    readonly property color accentHover: "#2356bd"
    readonly property color accentPressed: "#1c479e"
    readonly property color accentSoft: "#e2ebfd"
    readonly property color text: "#1f2328"
    readonly property color subtle: "#5b6470"
    readonly property color disabled: "#a5adb8"
    readonly property color line: "#dfe3e8"
    readonly property color fieldLine: "#8a94a1"
    readonly property color surface: "#ffffff"
    readonly property color page: "#f4f5f7"
    readonly property color hover: "#eef1f5"
    readonly property color pressed: "#e0e5ec"
    readonly property color danger: "#c22f2f"
    readonly property color dangerHover: "#a92626"
    readonly property color shadow: "#26101828"

    readonly property int radius: 12
    readonly property int smallRadius: 8
    readonly property int cell: 40        // height and width of a tool button
    readonly property int field: 36       // height of fields and text buttons
    readonly property int icon: 22
    readonly property int margin: 12
    readonly property int gap: 8

    readonly property int fontSize: 14
    readonly property int smallFont: 12
    readonly property int titleFont: 18
    readonly property int pageFont: 26

    readonly property int fast: App.reducedMotion ? 0 : 120
    readonly property int normal: App.reducedMotion ? 0 : 160
}
