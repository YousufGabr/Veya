import QtQuick
import ".."

// Lets the parts of a screen come in one after another: "part(delay)" goes from 0 to 1, starting "delay" ms after enter().
QtObject {
    id: root
    property real time: 1000              // ms since the screen came; at rest everything is there
    function part(delay) {
        const x = Math.max(0, Math.min(1, (time - delay) / 300))
        return 1 - Math.pow(1 - x, 3)
    }
    function enter() { if (Theme.slow > 0) run.restart(); else time = 1000 }
    function finish() { run.stop(); time = 1000 }
    property NumberAnimation run: NumberAnimation { target: root; property: "time"; from: 0; to: 620; duration: 620 }
}
