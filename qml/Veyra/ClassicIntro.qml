// 经典 (classic) palette startup intro — "Precision Darkroom" (~1.52 s).
//
// Always runs at a crisp, consistent 1.52 s pace (independent of startup music beats).
// Software-scene-graph safe: uses only Image, Rectangle, opacity and transforms with
// pre-baked soft edges (tools/qt_probe/make-intro-classic-light.py). No white flashes,
// lens flares, or plastic sweeps. Click or press any key to skip; drag moves the window.
import QtQuick

Item {
    id: intro
    // HomePage's real logo and title rects in this item's coordinates; refreshed on `frame`.
    property rect logoTarget: Qt.rect(width / 2 - 64, height * 0.22, 128, 85)
    property rect titleTarget: Qt.rect(width / 2 - 100, height * 0.36, 200, 34)
    property string skipText: ""
    property real ms: 0
    property bool running: false
    property real speed: 1
    property bool dismissing: false
    // Accepted for uniform intro host API in Main.qml; classic intro never beat-locks to music.
    property var musicClock: null
    property bool followMusic: false
    property int frames: 0
    property real worstFrameMs: 0

    readonly property real landAt: 580
    readonly property real handoffAt: 1040
    readonly property real total: 1520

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
    function outExpo(t) { return t >= 1 ? 1 : 1 - Math.pow(2, -10 * t) }
    function inOutQuart(t) { return t < 0.5 ? 8 * t * t * t * t : 1 - Math.pow(-2 * t + 2, 4) / 2 }
    function inOutSine(t) { return (1 - Math.cos(Math.PI * t)) / 2 }

    // Hard attack with damped physical thud on landing.
    function slamScale(t) {
        if (t < 390) return 1.32
        if (t < landAt) {
            const v = span(t, 390, landAt)
            return 1 + 0.32 * (1 - v * v * v)
        }
        const u = t - landAt
        return 1 - 0.026 * Math.exp(-u / 85) * Math.sin(2 * Math.PI * u / 190)
    }
    function shake(t, px, period, phase) {
        if (t < landAt) return 0
        const u = t - landAt
        return px * Math.exp(-u / 75) * Math.sin(2 * Math.PI * u / period + phase)
    }

    readonly property bool whiteAccent: Theme.accentWhite
    readonly property color lineAccent: whiteAccent ? "#F3F3F5" : "#FF8A3D"

    readonly property real glide: inOutQuart(at(handoffAt, total))
    readonly property real sceneAlpha: 1 - inOutSine(at(handoffAt + 60, total))
    readonly property real frameIn: outQuart(at(30, 320))
    readonly property real frameAlpha: frameIn * (1 - inOutSine(at(handoffAt - 60, handoffAt + 220)))
    readonly property real shakeX: shake(ms, 1.8, 42, 0) * (1 - glide)
    readonly property real shakeY: shake(ms, 1.3, 36, 1.1) * (1 - glide)

    // --- hero geometry -> seamless handoff to HomePage -----------------------
    readonly property real heroLogoW: Math.round(Math.min(184, Math.max(136, width * 0.145)))
    readonly property real heroLogoH: Math.round(heroLogoW * 240 / 360)
    readonly property real heroLogoX: (width - heroLogoW) / 2
    readonly property real heroLogoY: height * 0.44 - heroLogoH / 2

    readonly property real currentScale: mix(slamScale(ms), 1.0, glide)
    readonly property real logoW: mix(heroLogoW * currentScale, logoTarget.width, glide)
    readonly property real logoH: mix(heroLogoH * currentScale, logoTarget.height, glide)
    readonly property real logoX: mix(width / 2 - heroLogoW * currentScale / 2 + shakeX, logoTarget.x, glide)
    readonly property real logoY: mix(height * 0.44 - heroLogoH * currentScale / 2 + shakeY, logoTarget.y, glide)

    readonly property real heroTitleX: (width - titleTarget.width) / 2
    readonly property real heroTitleY: heroLogoY + heroLogoH + 20
    readonly property real titleReveal: outCubic(at(620, 960))
    readonly property real titleX: mix(heroTitleX, titleTarget.x, glide)
    readonly property real titleY: mix(heroTitleY + (1 - titleReveal) * 8, titleTarget.y, glide)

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

    // --- darkroom studio canvas ----------------------------------------------
    Rectangle {
        anchors.fill: parent
        radius: Theme.rWindow
        opacity: intro.sceneAlpha
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#121217" }
            GradientStop { position: 0.5; color: "#0B0B0F" }
            GradientStop { position: 1.0; color: "#070709" }
        }
    }

    // Subtle precision datum line across horizon
    Rectangle {
        readonly property real spread: outExpo(at(40, 420))
        width: intro.width * 0.48 * spread
        height: 1
        x: (intro.width - width) / 2
        y: Math.round(intro.height * 0.44)
        color: Qt.rgba(1, 1, 1, 0.08)
        opacity: intro.frameAlpha
    }

    // 16:9 optical corner viewfinder brackets contracting into focus
    Item {
        id: viewfinder
        readonly property real pad: (1 - intro.frameIn) * 32 + intro.glide * 24
        readonly property real bw: Math.min(intro.width * 0.56, 560) + pad * 2
        readonly property real bh: Math.min(intro.height * 0.46, 315) + pad * 2
        x: (intro.width - bw) / 2 + intro.shakeX * 0.4
        y: intro.height * 0.47 - bh / 2 + intro.shakeY * 0.4
        width: bw
        height: bh
        opacity: intro.frameAlpha * 0.85

        Repeater {
            model: [
                { rx: 0, ry: 0, dx: 1, dy: 1 },
                { rx: 1, ry: 0, dx: -1, dy: 1 },
                { rx: 0, ry: 1, dx: 1, dy: -1 },
                { rx: 1, ry: 1, dx: -1, dy: -1 }
            ]
            Item {
                required property var modelData
                x: modelData.rx * viewfinder.width
                y: modelData.ry * viewfinder.height
                Rectangle {
                    x: modelData.dx > 0 ? 0 : -18
                    y: modelData.dy > 0 ? 0 : -1.5
                    width: 18; height: 1.5
                    color: Qt.rgba(1, 1, 1, 0.24)
                }
                Rectangle {
                    x: modelData.dx > 0 ? 0 : -1.5
                    y: modelData.dy > 0 ? 0 : -18
                    width: 1.5; height: 18
                    color: Qt.rgba(1, 1, 1, 0.24)
                }
            }
        }
    }

    // Center focus anchor dot before wireframe locks
    Rectangle {
        readonly property real tIn: outCubic(at(0, 180))
        readonly property real tOut: 1 - outCubic(at(340, 480))
        width: 5; height: 5; radius: 2.5
        x: intro.width / 2 - width / 2
        y: intro.height * 0.44 - height / 2
        color: intro.lineAccent
        opacity: tIn * tOut
        visible: opacity > 0.01
    }

    // Soft restrained radial bloom behind the gamepad (settled on impact)
    Image {
        readonly property real bloom: outCubic(at(intro.landAt - 20, intro.landAt + 280))
        readonly property real settle: intro.mix(0.54, 0.0, intro.glide)
        readonly property real sz: intro.logoW * 2.35
        x: intro.logoX + intro.logoW / 2 - sz / 2
        y: intro.logoY + intro.logoH / 2 - sz / 2
        width: sz
        height: sz
        source: intro.whiteAccent ? "intro-classic-glow-white.png" : "intro-classic-glow-amber.png"
        asynchronous: true
        opacity: bloom * settle
        visible: opacity > 0.01
    }

    // Precision mechanical calibration ring expanding once on impact
    Image {
        readonly property real p: intro.outQuart(intro.at(intro.landAt, intro.landAt + 420))
        readonly property real ringSize: intro.heroLogoW * intro.mix(0.82, 2.05, p)
        x: intro.width / 2 - ringSize / 2
        y: intro.height * 0.44 - ringSize / 2
        width: ringSize
        height: ringSize
        source: intro.whiteAccent ? "intro-classic-ring-white.png" : "intro-classic-ring-amber.png"
        asynchronous: true
        opacity: intro.ms >= intro.landAt ? (1 - p) * 0.72 * (1 - intro.glide) : 0
        visible: opacity > 0.01
    }

    // Architectural wireframe lock-in before the solid gamepad slams down
    Image {
        readonly property real p: intro.outCubic(intro.at(160, 460))
        readonly property real fadeOutOutline: 1 - intro.at(intro.landAt - 40, intro.landAt + 60)
        readonly property real k: intro.mix(1.26, 1.0, p)
        width: intro.heroLogoW * k
        height: intro.heroLogoH * k
        x: (intro.width - width) / 2
        y: intro.height * 0.44 - height / 2
        source: "intro-classic-outline.png"
        sourceSize: Qt.size(Math.round(intro.heroLogoW * 1.3), Math.round(intro.heroLogoH * 1.3))
        asynchronous: true
        opacity: p * 0.75 * fadeOutOutline
        visible: opacity > 0.01
    }

    // Solid classic pixel gamepad (glides pixel-for-pixel onto HomePage logoImg)
    Image {
        x: intro.logoX
        y: intro.logoY
        width: intro.logoW
        height: intro.logoH
        source: "logo.png"
        sourceSize.width: Math.round(Math.max(intro.heroLogoW, intro.logoTarget.width) * 1.2)
        fillMode: Image.PreserveAspectFit
        opacity: intro.outCubic(intro.at(390, 500)) * (1 - intro.at(intro.total - 40, intro.total))
        visible: opacity > 0.01
    }

    // "Veyra NR Video" wordmark gliding straight into HomePage's title
    Text {
        x: intro.titleX + (intro.titleTarget.width - width) / 2
        y: intro.titleY
        text: "Veyra NR Video"
        color: "#F3F3F5"
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsH1
        font.weight: Font.DemiBold
        font.variableAxes: Theme.axesDemiBold
        font.letterSpacing: intro.mix(5.0, 0.0, intro.titleReveal)
        opacity: intro.titleReveal * (1 - intro.at(intro.total - 40, intro.total))
        visible: opacity > 0.01
    }

    // Restrained 2px accent underline sweeping open under title then fading before handoff
    Rectangle {
        readonly property real openP: intro.outQuart(intro.at(680, 960))
        readonly property real closeP: 1 - intro.inOutSine(intro.at(980, 1200))
        width: 88 * openP
        height: 2
        radius: 1
        x: (intro.width - width) / 2
        y: intro.heroTitleY + intro.titleTarget.height + 10
        color: intro.lineAccent
        opacity: openP * closeP * 0.85
        visible: opacity > 0.01
    }

    // Restrained film vignette & fine darkroom grain
    Image {
        anchors.fill: parent
        source: "intro-vignette.png"
        opacity: intro.sceneAlpha * 0.65
    }
    Image {
        anchors.fill: parent
        source: "intro-grain.png"
        fillMode: Image.Tile
        opacity: 0.06 * intro.sceneAlpha
    }

    Text {
        visible: intro.skipText.length > 0 && !intro.dismissing
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 22
        text: intro.skipText
        color: Qt.rgba(0.95, 0.95, 0.96, 0.36)
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        opacity: intro.outCubic(intro.at(350, 620)) * (1 - intro.at(intro.handoffAt, intro.handoffAt + 220))
    }
}
