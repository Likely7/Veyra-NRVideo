// 浅色 (light) palette startup intro — "Morning Atelier" (~1.48 s).
//
// Always runs at a calm, tactile 1.48 s pace (independent of startup music beats).
// Software-scene-graph safe: only Image, Rectangle, opacity and transforms with
// pre-baked morning mist and segmented aperture rings (make-intro-classic-light.py).
// Seamless pixel handoff onto HomePage's real logoImg and title.
import QtQuick

Item {
    id: intro
    property rect logoTarget: Qt.rect(width / 2 - 64, height * 0.22, 128, 85)
    property rect titleTarget: Qt.rect(width / 2 - 100, height * 0.36, 200, 34)
    property string skipText: ""
    property real ms: 0
    property bool running: false
    property real speed: 1
    property bool dismissing: false
    property var musicClock: null
    property bool followMusic: false
    property int frames: 0
    property real worstFrameMs: 0

    readonly property real landAt: 640
    readonly property real handoffAt: 1000
    readonly property real total: 1480

    signal frame()
    signal revealHome()
    signal finished()

    function start() { running = true; forceActiveFocus() }
    function skip() {
        if (dismissing || ms >= total) return
        if (ms < landAt) { dismiss(); return }
        if (ms < handoffAt) ms = handoffAt
        speed = 2.6
    }
    function dismiss() {
        if (dismissing) return
        dismissing = true
        revealHome()
        fadeOut.start()
    }
    NumberAnimation {
        id: fadeOut
        target: intro
        property: "opacity"
        to: 0
        duration: 180
        easing.type: Easing.OutCubic
        onFinished: intro.finished()
    }
    FrameAnimation {
        running: intro.running && !intro.dismissing
        onTriggered: {
            intro.frame()
            ++intro.frames
            if (intro.frames > 2) intro.worstFrameMs = Math.max(intro.worstFrameMs, frameTime * 1000)
            const step = Math.min(frameTime * 1000, 34)
            intro.ms = Math.min(intro.total, intro.ms + step * intro.speed)
            if (intro.ms >= intro.total) {
                intro.running = false
                intro.revealHome()
                intro.finished()
            }
        }
    }

    // --- easing helpers ------------------------------------------------------
    function clamp01(x) { return x < 0 ? 0 : x > 1 ? 1 : x }
    function span(t, a, b) { return clamp01((t - a) / (b - a)) }
    function at(a, b) { return span(ms, a, b) }
    function mix(a, b, t) { return a + (b - a) * t }
    function outCubic(t) { return 1 - Math.pow(1 - t, 3) }
    function outQuart(t) { return 1 - Math.pow(1 - t, 4) }
    function inOutQuart(t) { return t < 0.5 ? 8 * t * t * t * t : 1 - Math.pow(-2 * t + 2, 4) / 2 }
    function inOutSine(t) { return (1 - Math.cos(Math.PI * t)) / 2 }
    // Gentle spring rise: slight overshoot (1.025) settling gracefully like embossed paper.
    function paperSpring(t) {
        if (t <= 0) return 0
        if (t >= 1) return 1
        return 1 - Math.exp(-6.2 * t) * Math.cos(5.2 * t)
    }

    readonly property color dotAccent: Theme.accentWhite ? "#1A1E28" : "#E56717"
    readonly property real glide: inOutQuart(at(handoffAt, total))
    readonly property real sceneAlpha: 1 - inOutSine(at(handoffAt + 50, total))

    readonly property real mistIn: outCubic(at(0, 420))
    readonly property real ringsIn: outQuart(at(160, 680))
    readonly property real ringsOut: 1 - inOutSine(at(handoffAt - 40, handoffAt + 240))

    readonly property real logoEnter: paperSpring(at(240, 760))
    readonly property real logoAlpha: outCubic(at(240, 520))

    // --- hero geometry -> seamless handoff to HomePage -----------------------
    readonly property real heroLogoW: Math.round(Math.min(180, Math.max(134, width * 0.142)))
    readonly property real heroLogoH: Math.round(heroLogoW * 240 / 360)
    readonly property real currentScale: mix(mix(0.84, 1.0, logoEnter), 1.0, glide)
    readonly property real logoW: mix(heroLogoW * currentScale, logoTarget.width, glide)
    readonly property real logoH: mix(heroLogoH * currentScale, logoTarget.height, glide)
    readonly property real logoX: mix(width / 2 - heroLogoW * currentScale / 2, logoTarget.x, glide)
    readonly property real logoY: mix(height * 0.43 - heroLogoH * currentScale / 2 + (1 - logoEnter) * 10, logoTarget.y, glide)

    readonly property real heroTitleX: (width - titleTarget.width) / 2
    readonly property real heroTitleY: height * 0.43 + heroLogoW * 0.79
    readonly property real titleReveal: outCubic(at(620, 940))
    readonly property real titleX: mix(heroTitleX, titleTarget.x, glide)
    readonly property real titleY: mix(heroTitleY + (1 - titleReveal) * 7, titleTarget.y, glide)

    // --- input ---------------------------------------------------------------
    focus: true
    Keys.onPressed: event => { intro.skip(); event.accepted = true }
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        property point pressAt
        property bool moved: false
        onPressed: mouse => { pressAt = Qt.point(mouse.x, mouse.y); moved = false }
        onPositionChanged: mouse => {
            if (!pressed || moved || Math.hypot(mouse.x - pressAt.x, mouse.y - pressAt.y) < 6) return
            moved = true
            const w = intro.Window.window
            if (w && w.visibility === Window.Windowed) w.startSystemMove()
        }
        onClicked: if (!moved) intro.skip()
        onWheel: wheel => wheel.accepted = true
    }

    // --- calm alabaster paper canvas -----------------------------------------
    Rectangle {
        anchors.fill: parent
        radius: Theme.rWindow
        opacity: intro.sceneAlpha
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#F9FAFC" }
            GradientStop { position: 0.55; color: "#F1F4F8" }
            GradientStop { position: 1.0; color: "#E7ECF3" }
        }
    }

    // Morning atelier diffuse light mist (pre-baked warm apricot + airy sky)
    Image {
        readonly property real sz: Math.min(intro.width, intro.height) * intro.mix(0.76, 1.04, intro.mistIn)
        x: (intro.width - sz) / 2
        y: intro.height * 0.45 - sz / 2
        width: sz
        height: sz
        source: "intro-light-mist.png"
        asynchronous: true
        opacity: intro.mistIn * 0.92 * intro.sceneAlpha
    }

    // Delicate circular frosted paper disc nested cleanly inside the aperture rings
    Rectangle {
        readonly property real p: intro.outQuart(intro.at(80, 480))
        readonly property real d: intro.heroLogoW * 1.18 * intro.mix(0.88, 1.0, p)
        x: (intro.width - d) / 2
        y: intro.height * 0.43 - d / 2
        width: d
        height: d
        radius: d / 2
        color: Qt.rgba(1, 1, 1, 0.70)
        border.width: 1
        border.color: Qt.rgba(0.059, 0.090, 0.165, 0.08)
        opacity: p * intro.ringsOut
        visible: opacity > 0.01
    }

    // Outer segmented warm aperture ring counter-rotating into alignment
    Image {
        readonly property real sz: intro.heroLogoW * intro.mix(1.70, 1.46, intro.ringsIn) * intro.mix(1.0, 1.16, intro.glide)
        x: (intro.width - sz) / 2
        y: intro.height * 0.43 - sz / 2
        width: sz
        height: sz
        rotation: intro.mix(24, 0, intro.ringsIn)
        source: Theme.accentWhite ? "intro-light-ring-slate.png" : "intro-light-ring-warm.png"
        asynchronous: true
        opacity: intro.ringsIn * 0.65 * intro.ringsOut
        visible: opacity > 0.01
    }

    // Inner slate precision ring rotating opposite direction
    Image {
        readonly property real sz: intro.heroLogoW * intro.mix(1.48, 1.28, intro.ringsIn) * intro.mix(1.0, 1.12, intro.glide)
        x: (intro.width - sz) / 2
        y: intro.height * 0.43 - sz / 2
        width: sz
        height: sz
        rotation: intro.mix(-20, 0, intro.ringsIn)
        source: "intro-light-ring-slate.png"
        asynchronous: true
        opacity: intro.ringsIn * 0.45 * intro.ringsOut
        visible: opacity > 0.01
    }

    // Deep slate-graphite pixel gamepad gliding seamlessly onto HomePage logoImg
    Image {
        x: intro.logoX
        y: intro.logoY
        width: intro.logoW
        height: intro.logoH
        source: "logo-light.png"
        sourceSize.width: Math.round(Math.max(intro.heroLogoW, intro.logoTarget.width) * 1.2)
        fillMode: Image.PreserveAspectFit
        opacity: intro.logoAlpha * (1 - intro.at(intro.total - 40, intro.total))
        visible: opacity > 0.01
    }

    // "Veyra NR Video" deep-ink wordmark gliding straight into HomePage's title
    Text {
        x: intro.titleX + (intro.titleTarget.width - width) / 2
        y: intro.titleY
        text: "Veyra NR Video"
        color: "#14171F"
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsH1
        font.weight: Font.DemiBold
        font.variableAxes: Theme.axesDemiBold
        font.letterSpacing: intro.mix(4.0, 0.0, intro.titleReveal)
        opacity: intro.titleReveal * (1 - intro.at(intro.total - 40, intro.total))
        visible: opacity > 0.01
    }

    // Subtle accent registration pill below title
    Rectangle {
        readonly property real openP: intro.outQuart(intro.at(680, 940))
        readonly property real closeP: 1 - intro.inOutSine(intro.at(960, 1180))
        width: 56 * openP
        height: 2.5
        radius: 1.25
        x: (intro.width - width) / 2
        y: intro.heroTitleY + intro.titleTarget.height + 10
        color: intro.dotAccent
        opacity: openP * closeP * 0.78
        visible: opacity > 0.01
    }

    Text {
        visible: intro.skipText.length > 0 && !intro.dismissing
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 22
        text: intro.skipText
        color: Qt.rgba(0.078, 0.090, 0.122, 0.42)
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        opacity: intro.outCubic(intro.at(320, 580)) * (1 - intro.at(intro.handoffAt, intro.handoffAt + 200))
    }
}
