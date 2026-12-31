import QtQuick
import Whiteboard.Ui
import "components"

// The opening animation: a line flies in and writes the logo in one go, down to the head of the pen. The logo moves
// aside, the rest of the name comes out from under it, and then the name flies to its place at the top left of the
// start screen. Everything follows from "time", in ms, and each movement begins before the last one has come to rest.
// A click or a key ends it.
FocusScope {
    id: intro
    property Item home                    // the start screen below; set by Main.qml
    property real time: 0
    property alias running: run.running
    signal finished()

    // Everything is measured in the units of the logo, which is 1272 x 1108. The name with the line below it reaches
    // from 19 to 3012 and from 21 to 1351. The same measures are in BrandName.qml.
    readonly property real unit: Math.min(0.64 * width / 2993, 0.56 * height / 1330)
    readonly property point nib: Qt.point(622, 592)                       // the point of the pen
    readonly property real top_: height / 2 - 686 * unit
    readonly property real middle: width / 2 - 639 * unit                 // where the logo is drawn
    readonly property real side: width / 2 - 1515.5 * unit                // where it stands as the first letter
    readonly property bool ready: [under, over, underMap, overMap, collar, pen, e, y, a, tagline].every(i => i.status === Image.Ready)
    readonly property string look: Theme.dark ? "-dark" : ""

    // From 0 to 1 between two moments.
    function part(from, to) { return Math.max(0, Math.min(1, (time - from) / (to - from))) }
    function smooth(x) { return x * x * (3 - 2 * x) }
    function out(x) { return 1 - Math.pow(1 - x, 3) }
    // Sets off softly, is soon at full speed and comes to rest slowly.
    function glide(x) { return smooth(1 - Math.pow(1 - x, 1.6)) }

    // The way of the ink: the line, the stroke and the head of the pen are one movement. It keeps its speed until
    // "slower" and then loses it evenly, until the pen is out.
    readonly property real drawFrom: 60
    readonly property real slower: 1500
    readonly property real drawn: 2280
    readonly property real strokeLength: 3104 * unit
    readonly property real penLength: 400 * unit
    readonly property real wayLength: line.reach + strokeLength + penLength
    function way(t) {
        const late = drawn - slower, speed = wayLength / (slower - drawFrom + late / 2.4)
        const x = Math.max(0, Math.min(1, (t - slower) / late))
        return speed * (Math.max(0, Math.min(t, slower) - drawFrom) + late / 2.4 * (1 - Math.pow(1 - x, 2.4)))
    }
    readonly property real ink: way(time)
    readonly property real written: (ink - line.reach) / strokeLength    // above 1 while the pen is drawn
    // The pointed end of the stroke begins like that of the line, grows, and gets short for the head of the pen.
    readonly property real tip: 0.029 + 0.158 * step(0, 0.3) - 0.139 * step(0.8, 1.08)
    function step(from, to) { return smooth(Math.max(0, Math.min(1, (written - from) / (to - from)))) }

    readonly property real aside: glide(part(2000, 3060))
    readonly property real shine: -0.2 + 1.4 * part(2900, 3900)
    readonly property real leaves: 4150
    readonly property real lands: 5150
    readonly property real flown: glide(part(leaves, lands))
    readonly property bool flying: time > leaves

    property bool started: false
    property bool landed: false
    property bool ended: false
    property bool shownHome: false
    function begin() {
        if (!ready || !home || started) return
        started = true
        home.brandShown = 0
    }
    function finish() {
        if (ended) return
        ended = true
        run.running = false
        if (home) home.brandShown = 1
        finished()
    }
    function skip() {
        if (ended || landed || leave.running) return
        run.running = false
        if (home) { home.brandShown = 1; home.enter() }
        leave.start()
    }
    onTimeChanged: {
        if (time >= lands - 330 && !shownHome) { shownHome = true; home.enter() }
        if (time >= lands && !landed) { landed = true; home.brandShown = 1 }
    }
    OpacityAnimator { id: leave; target: intro; from: 1; to: 0; duration: Theme.normal; onFinished: intro.finish() }
    // The clock. The first pictures of a window come unevenly, so it starts after some of them. When the computer is held up
    // for a moment, the animation waits instead of jumping ahead.
    FrameAnimation {
        id: run
        property int warm: 0
        running: intro.ready && !!intro.home && !intro.ended
        onTriggered: {
            if (!intro.started) {
                page.update()
                if (++warm >= 18) intro.begin()
                return
            }
            intro.time = Math.min(intro.lands + 450, intro.time + Math.min(frameTime * 1000, 34))
            if (intro.time >= intro.lands + 450) intro.finish()
        }
    }
    Connections { target: App; function onScreenChanged() { if (App.screen !== "home") intro.finish() } }
    Timer { running: !intro.started; interval: 4000; onTriggered: intro.finish() }       // never in the way if a picture is missing

    Accessible.role: Accessible.Animation
    Accessible.name: "Veya"
    Keys.onPressed: event => { event.accepted = !landed; skip() }
    MouseArea { anchors.fill: parent; enabled: !intro.landed; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onPressed: intro.skip(); onWheel: wheel => wheel.accepted = true }

    Rectangle {
        id: page
        property bool blocksCanvas: true
        anchors.fill: parent
        color: Theme.page
        opacity: 1 - intro.smooth(intro.part(intro.lands - 380, intro.lands - 20))
        visible: opacity > 0
    }

    // The line that flies in from the right and becomes the tail of the logo. Its last piece lies under the stroke, which goes on
    // with the same point and the same colors and gets broader from there.
    FlowLine {
        id: line
        anchors.fill: parent
        readonly property real w: width
        readonly property real h: height
        readonly property real u: intro.unit
        readonly property point end: Qt.point(intro.middle + 620 * u, intro.top_ + 589 * u)
        readonly property point crest: Qt.point(end.x + 270 * u, end.y - 110 * u)
        readonly property real reach: length - 84 * u                    // up to where the stroke begins
        curve: [1.03 * w, 0.762 * h,
                1.0 * w, 0.774 * h, 0.965 * w, 0.779 * h, 0.94 * w, 0.779 * h,
                0.80 * w, 0.779 * h, crest.x + 0.115 * w, crest.y, crest.x, crest.y,
                crest.x - 125 * u, crest.y, end.x + 80 * u, end.y - 60 * u, end.x, end.y,
                end.x - 22 * u, end.y + 16.5 * u, end.x - 48 * u, end.y + 32 * u, end.x - 71.7 * u, end.y + 43.2 * u]
        colors: Theme.dark ? ["#3f86b0", Theme.teal, Theme.mint, "#99d3bb"] : [Theme.sea, Theme.teal, Theme.mint, "#99d3bb"]
        thickness: Math.max(2.5, 14 * u)
        tail: 260 * u; head: 90 * u
        to: intro.ink / length; past: Math.max(0, intro.ink - length)
        from: intro.way(intro.time - 520) / length
        visible: from < 1
    }

    // What the pen leaves behind on its way.
    FlowLine {
        id: trail
        anchors.fill: parent
        readonly property point start: Qt.point(intro.side + intro.nib.x * intro.unit, intro.top_ + intro.nib.y * intro.unit)
        property point goal: Qt.point(60, 60)
        readonly property real w: width
        readonly property real h: height
        curve: [start.x, start.y,
                start.x + 0.02 * w, start.y + 0.34 * h, goal.x + 0.05 * w, goal.y + 0.62 * h, goal.x, goal.y]
        colors: Theme.stroke.slice().reverse()
        thickness: Math.max(3, 24 * intro.unit)
        tail: 0.24 * width; head: 2
        to: intro.flown
        from: intro.glide(intro.part(intro.leaves + 170, intro.lands))
        opacity: intro.smooth(intro.part(intro.leaves + 260, intro.leaves + 420))      // not across the letters
        visible: opacity > 0 && from < 1
    }

    // The name: the logo and the letters.
    Item {
        id: name
        readonly property real small: intro.home && intro.home.landing ? intro.home.landing.height / (1108 * intro.unit) : 0.1
        readonly property real size: Math.pow(small, intro.flown)
        readonly property point at: { trail.curve; return trail.pointAt(intro.flown) }
        readonly property real px: intro.nib.x * intro.unit
        readonly property real py: intro.nib.y * intro.unit
        width: 3060 * intro.unit; height: 1130 * intro.unit
        // The point of the pen follows the path.
        x: intro.flying ? at.x - px : intro.middle + (intro.side - intro.middle) * intro.aside
        y: intro.flying ? at.y - py : intro.top_
        opacity: 1 - intro.part(intro.lands, intro.lands + 120)
        visible: opacity > 0
        transform: Scale { origin.x: name.px; origin.y: name.py; xScale: name.size; yScale: name.size }
        layer.enabled: intro.flying                                        // it gets small without flickering
        layer.smooth: true
        layer.mipmap: true

        component Letter: ShaderEffect {
            property Image art
            property real late: 0
            property point at: Qt.point(572 - 2112 * (1 - intro.glide(intro.part(2000 + late, 3060 + late))), 90.7)
            property size size: Qt.size(2474, 1032)
            x: at.x * intro.unit; y: at.y * intro.unit
            width: size.width * intro.unit; height: size.height * intro.unit
            fragmentShader: "qrc:/wb/ui/shaders/under.frag.qsb"
        }
        component Shape: Image {
            visible: false
            width: 2474 * intro.unit; height: 1032 * intro.unit
            sourceSize: Qt.size(width, height)
        }
        Shape { id: e; source: "image://wbicon/veya-e/" + String(Theme.text).slice(-6) }
        Shape { id: y; source: "image://wbicon/veya-y/" + String(Theme.text).slice(-6) }
        Shape { id: a; source: "image://wbicon/veya-a/" + String(Theme.text).slice(-6) }
        Letter { art: a }
        Letter { art: y; late: 50 }
        Letter { objectName: "introWord"; art: e; late: 100 }

        Item {
            id: mark
            objectName: "introMark"
            width: 1272 * intro.unit; height: 1108 * intro.unit

            component Part: Image {
                anchors.fill: parent
                visible: false
                sourceSize: Qt.size(width, height)
                asynchronous: true
            }
            component Drawn: ShaderEffect {
                anchors.fill: parent
                property real head: intro.written
                property real tip: intro.tip
                property real shine: intro.shine
                property size mapSize: Qt.size(636, 554)
                property var art
                property var map
                fragmentShader: "qrc:/wb/ui/shaders/reveal.frag.qsb"
            }
            component PenPart: ShaderEffect {
                anchors.fill: parent
                property var art
                property real head: intro.written
                property real tip: intro.tip
                property real stroke: 3104
                fragmentShader: "qrc:/wb/ui/shaders/pen.frag.qsb"
            }
            Part { id: under; source: "qrc:/wb/ui/brand/intro-under" + intro.look + ".svg" }
            Part { id: over; source: "qrc:/wb/ui/brand/intro-over" + intro.look + ".svg" }
            Part { id: pen; source: "qrc:/wb/ui/brand/intro-nib" + intro.look + ".svg" }
            Part { id: collar; source: "qrc:/wb/ui/brand/intro-collar" + intro.look + ".svg" }
            Image { id: underMap; visible: false; smooth: false; asynchronous: true; source: "qrc:/wb/ui/brand/intro-under-map.png" }
            Image { id: overMap; visible: false; smooth: false; asynchronous: true; source: "qrc:/wb/ui/brand/intro-over-map.png" }
            Drawn { art: under; map: underMap }
            Drawn { art: over; map: overMap }
            PenPart { art: pen }
            PenPart { art: collar }
        }
    }

    ShaderEffect {
        property var art: tagline
        property real amount: intro.smooth(intro.part(2520, 3500))
        x: intro.side + (200.5 - 90 * (1 - intro.out(intro.part(2520, 3500)))) * intro.unit
        y: intro.top_ + 1205 * intro.unit
        width: 2843 * intro.unit; height: 166 * intro.unit
        opacity: 1 - intro.part(intro.leaves - 60, intro.leaves + 200)
        visible: opacity > 0
        fragmentShader: "qrc:/wb/ui/shaders/wipe.frag.qsb"
        Image {
            id: tagline
            visible: false
            anchors.fill: parent
            sourceSize: Qt.size(width, height)
            source: "image://wbicon/veya-tagline/" + String(Theme.text).slice(-6)
        }
    }

    // A ring where the pen lands.
    Rectangle {
        readonly property real go: intro.part(intro.lands, intro.lands + 450)
        readonly property real reach: 34
        width: 2 * reach * (0.15 + 0.85 * intro.out(go)); height: width; radius: width / 2
        x: trail.goal.x - width / 2; y: trail.goal.y - height / 2
        color: "transparent"
        border { width: Math.max(1, reach * 0.09 * (1 - go)); color: Theme.dark ? Theme.mint : Theme.teal }
        opacity: 1 - go
        visible: go > 0 && go < 1
        antialiasing: true
    }

    // Where the pen lands; found when it is under way, because the window may have been resized.
    function aim() {
        if (!home || !home.landing) return
        const p = home.landing.mapToItem(intro, 0, 0), k = home.landing.height / 1108
        trail.goal = Qt.point(p.x + nib.x * k, p.y + nib.y * k)
    }
    onWidthChanged: aim()
    onFlyingChanged: aim()
}
