import QtQuick
import ".."

// A whole screen that fades and grows a little when it comes and goes. The animation runs on the render thread,
// because opening a board may keep this one busy meanwhile.
FocusScope {
    id: root
    property bool shown
    property real away: 1.03              // its size when it is gone
    property bool present: false          // also while it is leaving
    visible: present
    z: shown ? 2 : 1                      // the one that comes gets the presses
    opacity: 0
    property bool whole                   // goes as one picture, so that nothing shines through its parts
    layer.enabled: whole && leave.running
    layer.smooth: true
    Component.onCompleted: if (shown) { present = true; opacity = 1 }
    onShownChanged: {
        leave.stop(); come.stop()
        scale = 1
        if (Theme.slow === 0) { present = shown; opacity = shown ? 1 : 0; return }
        if (!shown) { leave.start(); return }
        opacity = 0
        present = true
        come.start()
    }
    ParallelAnimation {
        id: come
        OpacityAnimator { target: root; from: 0; to: 1; duration: Theme.normal }
        ScaleAnimator { target: root; from: root.away; to: 1; duration: Theme.slow; easing.type: Easing.OutCubic }
        onFinished: { root.opacity = 1; root.scale = 1 }
    }
    ParallelAnimation {
        id: leave
        OpacityAnimator { target: root; from: 1; to: 0; duration: Theme.normal; easing.type: Easing.OutCubic }
        ScaleAnimator { target: root; from: 1; to: root.away; duration: Theme.normal; easing.type: Easing.OutCubic }
        onFinished: { root.present = false; root.opacity = 0; root.scale = 1 }
    }
}
