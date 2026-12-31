pragma Singleton
import QtQuick
import Whiteboard.Ui

// All colors, sizes and durations. The colors come from the palette "Deluge" of the logo.
QtObject {
    readonly property bool dark: App.dark

    // The palette, from light to deep. "flow" and what follows are the gradients of the logo.
    readonly property color foam: "#e4fad0"
    readonly property color mint: "#6fd5af"
    readonly property color teal: "#2da3ad"
    readonly property color sea: "#264e7c"
    readonly property color ink: "#1f113c"
    readonly property color flowStart: mint                                 // main buttons, switches, sliders, progress
    readonly property color flowEnd: dark ? "#3bb0b8" : "#3cb0b7"
    readonly property color flowText: ink                                   // on them
    readonly property var stroke: dark ? [foam, mint, teal, "#3f86b0"] : [mint, teal, sea, ink]    // lines that are drawn

    readonly property color accent: dark ? "#6fd5af" : "#1a6a7e"
    readonly property color accentHover: dark ? "#8fe3c3" : "#155a6c"
    readonly property color accentPressed: dark ? "#b3efd6" : "#114a5a"
    readonly property color accentSoft: dark ? "#1f3e56" : "#d9f4e6"
    readonly property color accentText: dark ? "#1f113c" : "#ffffff"        // text and icons on it
    readonly property color text: dark ? "#eef8ee" : "#1f113c"
    readonly property color subtle: dark ? "#aab6cd" : "#565b7a"
    readonly property color disabled: dark ? "#6d6892" : "#a3a9bd"
    readonly property color line: dark ? "#382d5c" : "#d9e8e4"
    readonly property color fieldLine: dark ? "#6f6b9b" : "#86a3ab"
    readonly property color surface: dark ? "#21163e" : "#ffffff"
    readonly property color raised: dark ? "#2f2454" : "#ffffff"            // the chosen part of a row
    readonly property color page: dark ? "#170d2d" : "#f4faf5"
    readonly property color hover: dark ? "#2c214e" : "#eaf5f0"
    readonly property color pressed: dark ? "#392d62" : "#d8ebe5"
    readonly property color danger: dark ? "#ff8f96" : "#bf2f4a"
    readonly property color dangerHover: dark ? "#ffa9ae" : "#a5253e"
    readonly property color dangerText: dark ? "#2d0716" : "#ffffff"
    readonly property color tip: "#264e7c"                                  // tips and messages
    readonly property color tipHover: "#34639a"
    readonly property color tipAccent: "#aef0d3"
    readonly property color track: dark ? "#5a5285" : "#b3cbc9"             // scroll bars
    readonly property color faint: dark ? "#54709c" : "#9fc6c6"             // large pictures
    readonly property color edge: dark ? "#66ffffff" : "#40000000"          // around samples of colors
    readonly property color shade: dark ? "#a60d0620" : "#661f113c"         // behind dialogs
    readonly property color shadow: dark ? "#90080318" : "#2a1f113c"
    readonly property color glow: dark ? "#506fd5af" : "#552da3ad"          // under main buttons and cards

    readonly property int radius: 20
    readonly property int smallRadius: 12
    readonly property int cell: 40        // height and width of a tool button
    readonly property int field: 36       // height of fields and text buttons
    readonly property int icon: 22
    readonly property int margin: 12
    readonly property int gap: 8

    readonly property int fontSize: 14
    readonly property int smallFont: 12
    readonly property int titleFont: 18
    readonly property int pageFont: 26

    readonly property int fast: App.reducedMotion ? 0 : 140       // answers to the pointer
    readonly property int normal: App.reducedMotion ? 0 : 220     // popups, things that move a little
    readonly property int slow: App.reducedMotion ? 0 : 300       // whole screens and dialogs
}
