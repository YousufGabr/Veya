pragma Singleton
import QtQuick
import Whiteboard.Ui

// All colors, sizes and durations.
QtObject {
    readonly property bool dark: App.dark
    readonly property color accent: dark ? "#7fa8ff" : "#2a63d6"
    readonly property color accentHover: dark ? "#9abaff" : "#2356bd"
    readonly property color accentPressed: dark ? "#b4ccff" : "#1c479e"
    readonly property color accentSoft: dark ? "#2b3b5e" : "#e2ebfd"
    readonly property color accentText: dark ? "#0f1a2e" : "#ffffff"  // text and icons on it
    readonly property color text: dark ? "#eceef1" : "#1f2328"
    readonly property color subtle: dark ? "#a9b2be" : "#5b6470"
    readonly property color disabled: dark ? "#656e7a" : "#a5adb8"
    readonly property color line: dark ? "#3b414a" : "#dfe3e8"
    readonly property color fieldLine: dark ? "#7a8491" : "#8a94a1"
    readonly property color surface: dark ? "#24272c" : "#ffffff"
    readonly property color raised: dark ? "#363b43" : "#ffffff"  // the chosen part of a row
    readonly property color page: dark ? "#191b1f" : "#f4f5f7"
    readonly property color hover: dark ? "#30343b" : "#eef1f5"
    readonly property color pressed: dark ? "#3b4048" : "#e0e5ec"
    readonly property color danger: dark ? "#ff8a80" : "#c22f2f"
    readonly property color dangerHover: dark ? "#ffa49c" : "#a92626"
    readonly property color dangerText: dark ? "#2b0b08" : "#ffffff"
    readonly property color tip: dark ? "#3d434d" : "#2b3038"  // tips and messages
    readonly property color tipHover: dark ? "#535b67" : "#424a55"
    readonly property color track: dark ? "#5a626e" : "#b9c0ca"  // scroll bars
    readonly property color faint: dark ? "#5b636f" : "#b4bcc7"  // large pictures
    readonly property color edge: dark ? "#66ffffff" : "#40000000"  // around samples of colors
    readonly property color shade: dark ? "#99000000" : "#59101828"  // behind dialogs
    readonly property color shadow: dark ? "#80000000" : "#26101828"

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
