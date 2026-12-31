import QtQuick
import QtQuick.Effects
import Whiteboard.Ui
import "components"

// The opening animation: a line flies in and writes the logo, the name appears, and then the logo flies to its place
// at the top left of the start screen. Everything follows from "time", in ms. A click or a key ends it.
FocusScope {
    id: intro
    property Item home                    // the start screen below; set by Main.qml
    property real time: 0
    property alias running: run.running
    signal finished()

    // The logo is drawn in the units of its picture: the mark is 1272 x 1108 at (340, 232), the pen's point is at "nib".
    readonly property real unit: Math.min(0.335 * width / 1272, 0.80 * height / 1662)
    readonly property real left_: width / 2 - 1000 * unit
    readonly property real top_: height / 2 - 1063 * unit
    readonly property point nib: Qt.point(962, 824)
    readonly property bool ready: under.status === Image.Ready && over.status === Image.Ready && underMap.status === Image.Ready
                                  && overMap.status === Image.Ready && collar.status === Image.Ready && pen.status === Image.Ready
    readonly property string look: Theme.dark ? "-dark" : ""
    function sx(x) { return left_ + x * unit }
    function sy(y) { return top_ + y * unit }

    // From 0 to 1 between two moments.
    function part(from, to) { return Math.max(0, Math.min(1, (time - from) / (to - from))) }
    function smooth(x) { return x * x * (3 - 2 * x) }
    function out(x) { return 1 - Math.pow(1 - x, 3) }
    function back(x) { const y = x - 1; return 1 + 2.4 * y * y * y + 1.4 * y * y }
    // A smooth curve through points [moment, value], ascending or descending without overshooting.
    function through(points) {
        const n = points.length
        if (time <= points[0][0]) return points[0][1]
        if (time >= points[n - 1][0]) return points[n - 1][1]
        const slope = i => i < 0 || i >= n - 1 ? 0 : (points[i + 1][1] - points[i][1]) / (points[i + 1][0] - points[i][0])
        const tangent = i => { const a = slope(i - 1), b = slope(i); return a * b <= 0 ? 0 : 2 * a * b / (a + b) }
        let i = 0
        while (time > points[i + 1][0]) ++i
        const h = points[i + 1][0] - points[i][0], u = (time - points[i][0]) / h, v = 1 - u
        return (1 + 2 * u) * v * v * points[i][1] + u * v * v * h * tangent(i) + u * u * (3 - 2 * u) * points[i + 1][1] - u * u * v * h * tangent(i + 1)
    }

    readonly property real tip: 0.17      // length of the pointed end of the stroke, as a part of it
    readonly property real written: time < 1190 ? 0 : (1 - Math.pow(1 - part(1190, 2230), 1.4)) * (1 + tip)
    readonly property real shine: -0.2 + 1.4 * part(3000, 3650)
    readonly property real flown: through([[4620, 0], [4800, 0.07], [4930, 0.19], [5070, 0.38], [5200, 0.59], [5330, 0.77], [5470, 0.90], [5600, 0.965], [5870, 1]])
    readonly property real bigness: through([[4400, 1], [4560, 1.025], [4700, 0.97], [4800, 0.92], [4870, 0.86], [4930, 0.76], [5000, 0.59], [5070, 0.42], [5130, 0.27], [5200, 0.155], [5270, 0.09], [5400, 0.02], [5600, 0]])
    readonly property real squash: through([[4900, 1], [5070, 0.85], [5270, 0.82], [5420, 1]])
    readonly property bool flying: time > 4600

    property bool started: false
    property bool landed: false
    property bool ended: false
    onReadyChanged: begin()
    onHomeChanged: begin()
    function begin() {
        if (!ready || !home || started) return
        started = true
        home.markShown = 0; home.wordShown = 0
        run.start()
    }
    function finish() {
        if (ended) return
        ended = true
        run.stop()
        if (home) { home.markShown = 1; home.wordShown = 1 }
        finished()
    }
    function skip() {
        if (ended || landed || leave.running) return
        run.stop()
        if (home) { home.markShown = 1; home.wordShown = 1; home.enter() }
        leave.start()
    }
    onTimeChanged: {
        if (time >= 5560 && !shownHome) { shownHome = true; home.enter() }
        if (time >= 5870 && !landed) { landed = true; home.markShown = 1 }
        if (landed && home) home.wordShown = out(part(5930, 6230))
    }
    property bool shownHome: false
    NumberAnimation { id: run; target: intro; property: "time"; from: 0; to: 6500; duration: 6500; onFinished: intro.finish() }
    OpacityAnimator { id: leave; target: intro; from: 1; to: 0; duration: Theme.normal; onFinished: intro.finish() }
    Connections { target: App; function onScreenChanged() { if (App.screen !== "home") intro.finish() } }
    Timer { running: !intro.started; interval: 4000; onTriggered: intro.finish() }       // never in the way if a picture is missing

    Accessible.role: Accessible.Animation
    Accessible.name: "Veya"
    Keys.onPressed: event => { event.accepted = !landed; skip() }
    MouseArea { anchors.fill: parent; enabled: !intro.landed; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onPressed: intro.skip(); onWheel: wheel => wheel.accepted = true }

    Rectangle {
        property bool blocksCanvas: true
        anchors.fill: parent
        color: Theme.page
        opacity: 1 - intro.smooth(intro.part(5520, 5860))
        visible: opacity > 0
    }

    // The line that flies in from the right and becomes the tail of the logo.
    FlowLine {
        anchors.fill: parent
        readonly property real w: width
        readonly property real h: height
        readonly property point end: Qt.point(intro.sx(958), intro.sy(822))
        readonly property point crest: Qt.point(end.x + 270 * intro.unit, end.y - 92 * intro.unit)
        curve: [1.03 * w, 0.762 * h,
                1.0 * w, 0.774 * h, 0.965 * w, 0.779 * h, 0.94 * w, 0.779 * h,
                0.80 * w, 0.779 * h, crest.x + 0.115 * w, crest.y, crest.x, crest.y,
                crest.x - 130 * intro.unit, crest.y, end.x + 100 * intro.unit, end.y - 62 * intro.unit, end.x, end.y]
        colors: Theme.dark ? ["#3f86b0", Theme.teal, Theme.mint, "#99d3bb"] : [Theme.sea, Theme.teal, Theme.mint, "#99d3bb"]
        thickness: Math.max(2.5, 14 * intro.unit)
        tail: 260 * intro.unit; head: 90 * intro.unit * (1 - intro.part(1170, 1215))
        to: intro.through([[400, 0], [600, 0.22], [870, 0.56], [1000, 0.72], [1210, 1]])
        from: intro.through([[1040, 0], [1230, 0.28], [1430, 0.55], [1600, 0.80], [1740, 1]])
        visible: intro.time < 1760
    }

    // Joins the tail and the loop. In the finished logo the broad stroke lies over this place.
    FlowLine {
        anchors.fill: parent
        curve: [intro.sx(992), intro.sy(799), intro.sx(915), intro.sy(850), intro.sx(810), intro.sy(906), intro.sx(712), intro.sy(906)]
        colors: ["#99d3bb", "#6cc3bd", "#3f9fb8"]
        thickness: 30 * intro.unit
        tail: length; head: 60 * intro.unit * (1 - intro.part(1230, 1300))
        to: intro.part(1190, 1290)
        opacity: 1 - intro.part(1640, 1760)
        visible: intro.time > 1190 && opacity > 0
    }

    // What the pen leaves behind on its way.
    FlowLine {
        id: trail
        z: 1
        anchors.fill: parent
        readonly property point start: Qt.point(intro.sx(intro.nib.x), intro.sy(intro.nib.y))
        property point goal: Qt.point(60, 60)
        readonly property real w: width
        readonly property real h: height
        readonly property point low: Qt.point(start.x - 0.07 * w, 0.67 * h)
        curve: [start.x, start.y,
                start.x + 0.028 * w, start.y + 0.045 * h, start.x + 0.046 * w, start.y + 0.09 * h, start.x + 0.046 * w, start.y + 0.14 * h,
                start.x + 0.046 * w, start.y + 0.22 * h, low.x + 0.07 * w, low.y, low.x, low.y,
                low.x - 0.17 * w, low.y, goal.x + 0.05 * w, goal.y + 0.22 * h, goal.x, goal.y]
        colors: Theme.stroke.slice().reverse()
        thickness: Math.max(3, 24 * intro.unit)
        tail: 0.24 * width; head: 2
        to: intro.flown
        from: intro.through([[4860, 0], [5000, 0.06], [5200, 0.27], [5400, 0.55], [5600, 0.78], [5900, 1]])
        visible: intro.time > 4640 && intro.time < 5900
    }

    Item {
        id: mark
        objectName: "introMark"
        readonly property real small: 38 / (1108 * intro.unit)            // its size when it has landed
        readonly property real size: small + (1 - small) * intro.bigness
        readonly property point at: { trail.curve; return intro.flying ? trail.pointAt(intro.flown) : trail.start }
        width: 1272 * intro.unit; height: 1108 * intro.unit
        // The point of the pen follows the path.
        readonly property real px: (intro.nib.x - 340) * intro.unit
        readonly property real py: (intro.nib.y - 232) * intro.unit
        x: at.x - px; y: at.y - py
        visible: !intro.landed
        transform: Scale { origin.x: mark.px; origin.y: mark.py; xScale: mark.size * intro.squash; yScale: mark.size }
        layer.enabled: intro.flying
        layer.smooth: true
        layer.mipmap: true
        layer.effect: MultiEffect {
            blurEnabled: true
            blurMax: 24
            blur: intro.through([[4680, 0], [4900, 0.5], [5070, 0.75], [5330, 0.5], [5560, 0]])
            autoPaddingEnabled: true
        }

        component Part: Image {
            anchors.fill: parent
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
        Part { id: under; visible: false; source: "qrc:/wb/ui/brand/intro-under" + intro.look + ".svg" }
        Part { id: over; visible: false; source: "qrc:/wb/ui/brand/intro-over" + intro.look + ".svg" }
        Image { id: underMap; visible: false; smooth: false; asynchronous: true; source: "qrc:/wb/ui/brand/intro-under-map.png" }
        Image { id: overMap; visible: false; smooth: false; asynchronous: true; source: "qrc:/wb/ui/brand/intro-over-map.png" }
        Drawn { art: under; map: underMap }
        Part {
            id: pen
            readonly property real there: intro.out(intro.part(2590, 2780))
            source: "qrc:/wb/ui/brand/intro-nib" + intro.look + ".svg"
            opacity: intro.part(2590, 2650)
            transform: Translate { x: (1 - pen.there) * 105 * intro.unit; y: (1 - pen.there) * -138 * intro.unit }
        }
        Drawn { art: over; map: overMap }
        Part {
            id: collar
            source: "qrc:/wb/ui/brand/intro-collar" + intro.look + ".svg"
            opacity: intro.part(2440, 2520)
            transform: Scale { origin.x: 850 * intro.unit; origin.y: 285 * intro.unit; xScale: 0.5 + 0.5 * intro.back(intro.part(2440, 2640)); yScale: xScale }
        }
    }

    component Ripple: Rectangle {
        property point middle
        property real reach
        property real go
        width: 2 * reach * (0.15 + 0.85 * intro.out(go)); height: width; radius: width / 2
        x: middle.x - width / 2; y: middle.y - height / 2
        color: "transparent"
        border { width: Math.max(1, reach * 0.09 * (1 - go)); color: Theme.dark ? Theme.mint : Theme.teal }
        opacity: 1 - go
        visible: go > 0 && go < 1
        antialiasing: true
    }
    Ripple { middle: trail.start; reach: 105 * intro.unit; go: intro.part(2740, 3180) }
    Ripple { middle: Qt.point(trail.goal.x, trail.goal.y); reach: 34; go: intro.part(5870, 6400) }

    // The name.
    Repeater {
        model: ["v", "e", "y", "a"]
        Image {
            required property string modelData
            required property int index
            readonly property real come: intro.out(intro.part(2800 + index * 75, 3130 + index * 75))
            readonly property real go: intro.part(4400 + index * 45, 4530 + index * 45)
            x: intro.sx(602); y: intro.sy(1436) + (1 - come) * 70 * intro.unit
            width: 844 * intro.unit; height: 352 * intro.unit
            sourceSize: Qt.size(width, height)
            source: "image://wbicon/veya-" + modelData + "/" + String(Theme.text).slice(-6)
            opacity: come * (1 - go)
            visible: opacity > 0
        }
    }
    ShaderEffect {
        property var art: tagline
        property real amount: intro.smooth(intro.part(3080, 3640))
        x: intro.sx(460); y: intro.sy(1828)
        width: 1128 * intro.unit; height: 66 * intro.unit
        opacity: 1 - intro.part(4400, 4560)
        visible: amount > 0 && opacity > 0
        fragmentShader: "qrc:/wb/ui/shaders/wipe.frag.qsb"
        Image {
            id: tagline
            visible: false
            anchors.fill: parent
            sourceSize: Qt.size(width, height)
            source: "image://wbicon/veya-tagline/" + String(Theme.subtle).slice(-6)
        }
    }

    // Where the pen lands; found when it is under way, because the window may have been resized.
    function aim() {
        if (!home || !home.landing) return
        const p = home.landing.mapToItem(intro, 0, 0), k = home.landing.height / 1108
        trail.goal = Qt.point(p.x + (nib.x - 340) * k, p.y + (nib.y - 232) * k)
    }
    onWidthChanged: aim()
    onFlyingChanged: aim()
}
