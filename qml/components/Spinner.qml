import QtQuick
import Whiteboard.Ui
import ".."

// Turns while something is loading. Nothing is drawn while it is hidden, and it stands still if Windows
// animations are off, so there should be a text beside it.
Icon {
    id: root
    name: "spinner"
    size: 18
    color: Theme.accent
    RotationAnimator { target: root; running: root.visible && !App.reducedMotion; from: 0; to: 360; duration: 900; loops: Animation.Infinite }
}
