import QtQuick
import ".."

// The backdrop behind the lists and the settings. It flows on a little when "stir" is called and rests otherwise,
// so nothing is drawn while nothing happens.
ShaderEffect {
    id: root
    property real phase: 0
    property real strength: Theme.dark ? 0.42 : 0.30
    property real aspect: height > 0 ? width / height : 1
    property color page: Theme.page
    property color first: Theme.dark ? Theme.teal : Theme.foam
    property color second: Theme.dark ? Theme.sea : "#c4efdd"
    property color third: Theme.dark ? "#2b2a66" : "#c5e8ea"
    blending: false
    fragmentShader: "qrc:/wb/ui/shaders/aurora.frag.qsb"
    Behavior on page { ColorAnimation { duration: Theme.normal } }
    function stir() { if (Theme.slow > 0) { flowing.to = phase + 0.8; flowing.restart() } }
    NumberAnimation { id: flowing; target: root; property: "phase"; duration: 1300; easing.type: Easing.OutCubic }
}
