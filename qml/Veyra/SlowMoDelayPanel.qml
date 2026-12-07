// Settings -> Compare with original -> Slow-motion delay test. `delay` is the
// SlowMoDelay object (VersionCompare.slowMo, SlowMoDelay.h): the page imports
// one phone slow-motion clip per app, marks the button and screen boxes on a
// preview, starts the background analysis and lets the user check each trial.
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

ColumnLayout {
    id: slow
    objectName: "slowmo-delay"
    property var delay: null
    // A PresentMon run is in progress: decoding now would be counted in it.
    property bool locked: false
    property string side: "original"
    // Which box a drag on the preview draws: input | screen.
    property string marking: "input"
    readonly property var info: delay ? (delay[side] || ({})) : ({})
    readonly property var summary: delay ? (delay.summary || ({})) : ({})
    readonly property bool busy: !!delay && delay.busySide.length > 0
    readonly property bool hasPreview: !!info.preview && info.preview.length > 0
    readonly property var trials: info.trials || []
    readonly property var stats: info.stats || ({})
    readonly property int minimum: delay ? delay.minimumTrials : 10
    readonly property color inputTone: Theme.accentFrom
    readonly property color screenTone: Theme.padCross
    spacing: 12
    Layout.fillWidth: true

    function ms(value) {
        if (value === undefined || value === null || isNaN(value)) return "—"
        return Number(value).toFixed(Math.abs(value) < 10 ? 2 : 1) + " ms"
    }
    function signedMs(value) {
        if (value === undefined || value === null || isNaN(value)) return "—"
        return (value > 0 ? "+" : value < 0 ? "−" : "±") + ms(Math.abs(value))
    }
    function countFor(which) {
        const m = delay ? delay[which] : null
        return m && m.stats ? m.stats.count : 0
    }
    function keptCount() {
        let n = 0
        for (const t of trials) n += t.accepted ? 1 : 0
        return n
    }
    function fpsText(value) { return value > 0 ? Number(value).toFixed(value % 1 === 0 ? 0 : 1) : "—" }
    function verdictText() {
        if (!summary.comparable) return qsTr("Analyze a clip for each app to compare them.")
        if (!summary.clear) return qsTr("No clear difference: the 95% range includes zero, or the change is under one camera frame.")
        return summary.delta < 0 ? qsTr("This build reaches the screen about %1 sooner.").arg(ms(Math.abs(summary.delta)))
                                 : qsTr("This build reaches the screen about %1 later.").arg(ms(Math.abs(summary.delta)))
    }

    // Lazy, as in VersionComparePanel: the platform dialog loads only when used.
    Loader {
        id: picker
        active: false
        onLoaded: item.open()
        sourceComponent: Component {
            FileDialog {
                title: qsTr("Choose the slow-motion clip for %1").arg(slow.side === "original" ? qsTr("the original Veyra") : qsTr("this build"))
                nameFilters: [qsTr("Videos (*.mov *.mp4 *.m4v *.mkv *.avi *.webm *.3gp)"), qsTr("All files (*)")]
                onAccepted: {
                    slow.delay.importVideo(slow.side, selectedFile)
                    picker.active = false
                }
                onRejected: picker.active = false
            }
        }
    }
    function pickVideo() {
        if (picker.active && picker.item) picker.item.open()
        else picker.active = true
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        VH2 { text: qsTr("Slow-motion delay test"); Layout.fillWidth: true }
        VTag { text: qsTr("End to end"); kind: "acc" }
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("Film the controller (or mouse) and the monitor together in slow motion. Each press is matched with the first change on screen, so this measures the whole chain: controller, PS5, capture card, Veyra and monitor. Only Veyra differs between the two clips, so the difference between the two medians is the difference between the apps. It is the one delay number that works for the original too.")
        color: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsBody
        wrapMode: Text.WordWrap
    }

    VGroup {
        objectName: "slowmo-steps"
        VRow {
            hintBelow: true
            label: qsTr("1 · Set up the phone")
            hint: qsTr("Prop it on something steady, not in your hand, with the button and part of the screen both in the picture and sharp. Lock focus and exposure (on iPhone, press and hold on the picture). Use the highest slow-motion rate: 240 fps is good; 120 fps works but is half as exact.")
        }
        VRow {
            hintBelow: true
            label: qsTr("2 · Pick the press")
            hint: qsTr("Use a button whose result appears at once over a big area, with the game camera still: opening the GTA map or the pause menu is ideal. Rest your thumb on the button and press sharply. With a mouse, film the mouse button and click.")
        }
        VRow {
            hintBelow: true
            label: qsTr("3 · Film each app")
            hint: qsTr("One clip for the original Veyra and one for this build: same scene, preset, window or fullscreen. About 15 presses per clip, one every 1–2 seconds, closing the menu in between. At least %1 good trials per app are needed; 20 is better.").arg(slow.minimum)
        }
        VRow {
            hintBelow: true
            label: qsTr("4 · Analyze")
            hint: qsTr("Copy the phone's own file to this PC (messaging apps and edits often convert it to 30 fps). Import each clip on its side below, drag one box around the button and one around the part of the screen that changes, then press Analyze and check the trials.")
        }
    }

    VSeg {
        objectName: "slowmo-side"
        options: [{ id: "original", label: qsTr("Original · %1").arg(slow.countFor("original")) },
                  { id: "fork", label: qsTr("This build · %1").arg(slow.countFor("fork")) }]
        current: slow.side
        enabled: !slow.busy
        onPicked: id => { slow.side = id; slow.marking = "input" }
    }

    VGroup {
        VRow {
            objectName: "slowmo-clip"
            label: qsTr("Clip")
            hint: slow.info.videoName && slow.info.videoName.length > 0
                  ? qsTr("%1 · %2×%3 · %4 s · %5").arg(slow.info.videoName).arg(slow.info.width).arg(slow.info.height)
                        .arg(Number(slow.info.durationSeconds || 0).toFixed(1)).arg(slow.info.codec || "")
                  : qsTr("No clip yet for %1").arg(slow.side === "original" ? qsTr("the original Veyra") : qsTr("this build"))
            Row {
                spacing: 8
                VButton {
                    objectName: "slowmo-import"
                    text: slow.info.videoName && slow.info.videoName.length > 0 ? qsTr("Replace clip…") : qsTr("Import clip…")
                    enabled: !!slow.delay && !slow.busy && !slow.locked
                    onClicked: slow.pickVideo()
                }
                VButton {
                    ghost: true
                    text: qsTr("Open folder")
                    enabled: !!slow.delay
                    onClicked: slow.delay.openFolder(slow.side)
                }
            }
        }
        VRow {
            objectName: "slowmo-fps"
            visible: slow.info.videoName && slow.info.videoName.length > 0
            label: qsTr("Camera frame rate")
            hint: slow.info.declaredFps > 0
                  ? qsTr("The file says %1 fps; using %2 fps. Pick the rate the phone really filmed at if they differ.").arg(slow.fpsText(slow.info.declaredFps)).arg(slow.fpsText(slow.info.fps))
                  : qsTr("The file has no frame rate. Pick the rate the phone filmed at.")
            VSeg {
                options: [{ id: "auto", label: qsTr("File") }, { id: "120", label: "120" }, { id: "240", label: "240" },
                          { id: "480", label: "480" }, { id: "960", label: "960" }]
                current: slow.info.fpsOverride > 0 ? String(Math.round(slow.info.fpsOverride)) : "auto"
                enabled: !slow.busy
                onPicked: id => slow.delay.setFpsOverride(slow.side, id === "auto" ? 0 : Number(id))
            }
        }
    }

    // --- the two boxes -------------------------------------------------------
    RowLayout {
        Layout.fillWidth: true
        visible: slow.hasPreview
        spacing: 10
        Text {
            Layout.fillWidth: true
            text: slow.marking === "input" ? qsTr("Drag on the picture to mark the button (or the press LED).")
                                           : qsTr("Drag on the picture to mark the part of the screen that changes.")
            color: Theme.t2
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsSmall
            wrapMode: Text.WordWrap
        }
        VSeg {
            objectName: "slowmo-marking"
            options: [{ id: "input", label: qsTr("Button box") }, { id: "screen", label: qsTr("Screen box") }]
            current: slow.marking
            enabled: !slow.busy
            onPicked: id => slow.marking = id
        }
    }
    Rectangle {
        id: stage
        objectName: "slowmo-preview"
        visible: slow.hasPreview
        Layout.fillWidth: true
        implicitHeight: visible ? Math.min(480, width * Math.max(1, slow.info.height || 9) / Math.max(1, slow.info.width || 16)) : 0
        radius: Theme.rCtl
        color: Theme.videoBlack
        border.width: 1
        border.color: Theme.stroke
        clip: true
        readonly property real pw: picture.paintedWidth
        readonly property real ph: picture.paintedHeight
        readonly property real px: (width - pw) / 2
        readonly property real py: (height - ph) / 2

        Image {
            id: picture
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            source: slow.hasPreview ? slow.info.preview : ""
            cache: false
            asynchronous: true
            smooth: true
        }

        component RegionBox: Rectangle {
            property var region: null
            property color tone: "white"
            property string caption: ""
            visible: !!region && stage.pw > 0
            x: stage.px + (region ? region.x : 0) * stage.pw
            y: stage.py + (region ? region.y : 0) * stage.ph
            width: (region ? region.w : 0) * stage.pw
            height: (region ? region.h : 0) * stage.ph
            color: Qt.rgba(tone.r, tone.g, tone.b, 0.16)
            border.width: 2
            border.color: tone
            Rectangle {
                x: 2; y: 2
                width: tag.implicitWidth + 8
                height: tag.implicitHeight + 2
                radius: 3
                color: parent.tone
                Text {
                    id: tag
                    anchors.centerIn: parent
                    text: parent.parent.caption
                    color: "#101014"
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsEyebrow
                    font.weight: Font.DemiBold
                }
            }
        }
        RegionBox { objectName: "slowmo-input-box"; region: slow.info.inputRegion || null; tone: slow.inputTone; caption: qsTr("BUTTON") }
        RegionBox { objectName: "slowmo-screen-box"; region: slow.info.screenRegion || null; tone: slow.screenTone; caption: qsTr("SCREEN") }

        Rectangle {
            visible: drawer.pressed
            x: Math.min(drawer.sx, drawer.ex)
            y: Math.min(drawer.sy, drawer.ey)
            width: Math.abs(drawer.ex - drawer.sx)
            height: Math.abs(drawer.ey - drawer.sy)
            color: "transparent"
            border.width: 2
            border.color: slow.marking === "input" ? slow.inputTone : slow.screenTone
        }
        MouseArea {
            id: drawer
            objectName: "slowmo-drawer"
            anchors.fill: parent
            enabled: !!slow.delay && !slow.busy
            cursorShape: Qt.CrossCursor
            // The settings page scrolls: keep the drag from becoming a flick.
            preventStealing: true
            property real sx: 0
            property real sy: 0
            property real ex: 0
            property real ey: 0
            function cx(x) { return Math.max(stage.px, Math.min(stage.px + stage.pw, x)) }
            function cy(y) { return Math.max(stage.py, Math.min(stage.py + stage.ph, y)) }
            onPressed: mouse => { sx = ex = cx(mouse.x); sy = ey = cy(mouse.y) }
            onPositionChanged: mouse => { ex = cx(mouse.x); ey = cy(mouse.y) }
            onReleased: {
                const w = Math.abs(ex - sx), h = Math.abs(ey - sy)
                if (w < 4 || h < 4 || stage.pw <= 0 || stage.ph <= 0) return
                slow.delay.setRegion(slow.side, slow.marking, (Math.min(sx, ex) - stage.px) / stage.pw,
                                     (Math.min(sy, ey) - stage.py) / stage.ph, w / stage.pw, h / stage.ph)
                if (slow.marking === "input" && !slow.info.screenRegion) slow.marking = "screen"
            }
        }
    }

    // --- analysis ------------------------------------------------------------
    VGroup {
        visible: slow.hasPreview || slow.busy
        VRow {
            objectName: "slowmo-analyze-row"
            label: qsTr("Analyze")
            hint: slow.locked ? qsTr("Wait for the measurement above to finish.")
                  : qsTr("Decodes the clip once in the background with up to 3 CPU cores, about a minute per minute of 240 fps video. Run it after playing.")
            VButton {
                objectName: "slowmo-analyze"
                primary: true
                text: slow.info.analyzed ? qsTr("Analyze again") : qsTr("Analyze")
                enabled: !!slow.delay && !!slow.info.canAnalyze && !slow.busy && !slow.locked
                onClicked: slow.delay.analyze(slow.side)
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 6
            spacing: 6
            visible: slow.busy
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: !slow.delay ? ""
                          : slow.delay.phase === "opening" ? qsTr("Opening the clip…")
                          : qsTr("Analyzing %1 · %2%").arg(slow.delay.busySide === "original" ? qsTr("original") : qsTr("this build"))
                                .arg(Math.round(slow.delay.progress * 100))
                    color: Theme.t1
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsBody
                    font.weight: Font.Medium
                }
                VButton {
                    objectName: "slowmo-cancel"
                    text: qsTr("Cancel")
                    onClicked: slow.delay.cancel()
                }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 6
                radius: 3
                color: Theme.tint(0.08)
                Rectangle {
                    height: parent.height
                    radius: 3
                    color: Theme.accent
                    width: slow.delay ? parent.width * Math.min(1, slow.delay.progress) : 0
                }
            }
        }
    }
    Text {
        objectName: "slowmo-message"
        Layout.fillWidth: true
        visible: !!slow.delay && slow.delay.message.length > 0
        text: slow.delay ? slow.delay.message : ""
        color: slow.delay && slow.delay.messageIsError ? Theme.warn : Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
    Repeater {
        model: slow.info.warnings || []
        delegate: Text {
            required property var modelData
            Layout.fillWidth: true
            text: modelData
            color: Theme.warn
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsSmall
            wrapMode: Text.WordWrap
        }
    }

    // --- trials --------------------------------------------------------------
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 4
        visible: slow.trials.length > 0
        VH3 { text: qsTr("Trials · %1 kept of %2").arg(slow.keptCount()).arg(slow.trials.length); Layout.fillWidth: true }
        VButton {
            ghost: true
            text: qsTr("Clear trials")
            enabled: !slow.busy
            onClicked: slow.delay.clearTrials(slow.side)
        }
    }
    Text {
        Layout.fillWidth: true
        visible: slow.trials.length > 0
        text: qsTr("Each strip is one column per camera frame: the button box on top, the screen box below. Orange marks the press, blue the first screen change. If a mark is off, move it a frame at a time; reject trials you can't trust.")
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
    Repeater {
        objectName: "slowmo-trials"
        model: slow.trials
        delegate: Rectangle {
            id: card
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: body.implicitHeight + 16
            radius: Theme.rCtl
            color: Theme.card2
            border.width: 1
            border.color: modelData.accepted ? Theme.stroke : Theme.tint(0.04)
            opacity: modelData.accepted ? 1 : 0.72
            ColumnLayout {
                id: body
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 8
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        text: "#" + (card.modelData.index + 1)
                        color: Theme.t3
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.fsSmall
                    }
                    Text {
                        text: card.modelData.frames > 0 ? slow.ms(card.modelData.delayMs) : qsTr("no response")
                        color: card.modelData.accepted ? Theme.t1 : Theme.t3
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        font.weight: Font.DemiBold
                        font.strikeout: !card.modelData.accepted && card.modelData.frames > 0
                    }
                    Text {
                        Layout.fillWidth: true
                        text: card.modelData.frames > 0
                              ? qsTr("%1 frames at %2 fps · ±%3").arg(card.modelData.frames).arg(slow.fpsText(card.modelData.fps)).arg(slow.ms(card.modelData.frameMs))
                              : ""
                        color: Theme.t3
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsSmall
                        elide: Text.ElideRight
                    }
                    VTag {
                        text: card.modelData.method === "manual" ? qsTr("By hand")
                              : card.modelData.method === "video-adjusted" ? qsTr("Adjusted") : qsTr("Auto")
                        kind: card.modelData.method === "video-auto" ? "" : "exp"
                    }
                    VButton {
                        ghost: true
                        text: card.modelData.accepted ? qsTr("Reject") : qsTr("Keep")
                        enabled: !slow.busy && (card.modelData.accepted || card.modelData.frames > 0)
                        onClicked: slow.delay.setAccepted(slow.side, card.modelData.index, !card.modelData.accepted)
                    }
                    VButton {
                        ghost: true
                        visible: card.modelData.method === "manual"
                        text: qsTr("Remove")
                        enabled: !slow.busy
                        onClicked: slow.delay.removeTrial(slow.side, card.modelData.index)
                    }
                }
                Text {
                    Layout.fillWidth: true
                    visible: card.modelData.reason.length > 0
                    text: card.modelData.reason
                    color: card.modelData.accepted ? Theme.t3 : Theme.warn
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsSmall
                    wrapMode: Text.WordWrap
                }
                // Shrunk to fit (down to 60%), scrolled sideways beyond that.
                Flickable {
                    id: stripView
                    Layout.fillWidth: true
                    visible: card.modelData.strip.length > 0
                    readonly property bool wide: strip.width > width + 1
                    implicitHeight: visible ? strip.height + (wide ? 10 : 0) : 0
                    contentWidth: strip.width
                    contentHeight: strip.height
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    flickableDirection: Flickable.HorizontalFlick
                    ScrollBar.horizontal: ScrollBar { policy: stripView.wide ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
                    Image {
                        id: strip
                        readonly property real fit: implicitWidth > 0 ? Math.max(0.6, Math.min(1, stripView.width / implicitWidth)) : 1
                        width: implicitWidth * fit
                        height: implicitHeight * fit
                        source: card.modelData.strip
                        cache: false
                        smooth: true
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    visible: card.modelData.canNudge
                    spacing: 6
                    Text {
                        height: 28
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("Press")
                        color: slow.inputTone
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsSmall
                    }
                    VButton { text: qsTr("−1 frame"); enabled: !slow.busy; onClicked: slow.delay.nudge(slow.side, card.modelData.index, "press", -1) }
                    VButton { text: qsTr("+1 frame"); enabled: !slow.busy; onClicked: slow.delay.nudge(slow.side, card.modelData.index, "press", 1) }
                    Item { width: 10; height: 1 }
                    Text {
                        height: 28
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("Screen change")
                        color: slow.screenTone
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsSmall
                    }
                    VButton { text: qsTr("−1 frame"); enabled: !slow.busy; onClicked: slow.delay.nudge(slow.side, card.modelData.index, "response", -1) }
                    VButton { text: qsTr("+1 frame"); enabled: !slow.busy; onClicked: slow.delay.nudge(slow.side, card.modelData.index, "response", 1) }
                }
            }
        }
    }

    VGroup {
        VRow {
            objectName: "slowmo-manual"
            label: qsTr("Add a trial by hand")
            hint: qsTr("If a clip will not analyze, step through it frame by frame in any player and count the frames from the press to the first screen change.")
            hintBelow: true
            Row {
                spacing: 8
                DialogTextField {
                    id: manualFrames
                    objectName: "slowmo-manual-frames"
                    width: 76
                    placeholder: qsTr("frames")
                    validator: IntValidator { bottom: 1; top: 100000 }
                }
                DialogTextField {
                    id: manualFps
                    objectName: "slowmo-manual-fps"
                    width: 76
                    placeholder: qsTr("fps")
                    text: "240"
                    validator: DoubleValidator { bottom: 1; top: 10000; decimals: 3; notation: DoubleValidator.StandardNotation; locale: "C" }
                }
                VButton {
                    objectName: "slowmo-manual-add"
                    text: qsTr("Add")
                    enabled: !!slow.delay && !slow.busy && Number(manualFrames.text) > 0 && Number(manualFps.text) > 0
                    onClicked: {
                        if (slow.delay.addManual(slow.side, Number(manualFrames.text), Number(manualFps.text))) manualFrames.text = ""
                    }
                }
            }
        }
    }

    // --- both apps -----------------------------------------------------------
    VH3 { text: qsTr("Result"); Layout.topMargin: 4 }
    VGroup {
        objectName: "slowmo-summary"
        VRow {
            label: qsTr("Original Veyra")
            hint: slow.summary.original && slow.summary.original.count > 0
                  ? qsTr("p95 %1 · %2 trials").arg(slow.ms(slow.summary.original.p95)).arg(slow.summary.original.count) : qsTr("No trials yet")
            hintColor: slow.summary.original && slow.summary.original.count >= slow.minimum ? Theme.t3 : Theme.warn
            value: slow.summary.original && slow.summary.original.count > 0 ? slow.ms(slow.summary.original.median) : "—"
        }
        VRow {
            label: qsTr("This build")
            hint: slow.summary.fork && slow.summary.fork.count > 0
                  ? qsTr("p95 %1 · %2 trials").arg(slow.ms(slow.summary.fork.p95)).arg(slow.summary.fork.count) : qsTr("No trials yet")
            hintColor: slow.summary.fork && slow.summary.fork.count >= slow.minimum ? Theme.t3 : Theme.warn
            value: slow.summary.fork && slow.summary.fork.count > 0 ? slow.ms(slow.summary.fork.median) : "—"
        }
        VRow {
            objectName: "slowmo-difference"
            visible: !!slow.summary.comparable
            label: qsTr("Difference (median)")
            hint: qsTr("95% range %1 to %2").arg(slow.signedMs(slow.summary.low)).arg(slow.signedMs(slow.summary.high))
            hintColor: !slow.summary.clear ? Theme.t3 : slow.summary.delta < 0 ? Theme.ok : Theme.err
            value: slow.signedMs(slow.summary.delta)
        }
    }
    Text {
        objectName: "slowmo-verdict"
        Layout.fillWidth: true
        text: slow.verdictText() + (slow.summary.comparable && !slow.summary.enough
                                    ? " " + qsTr("Fewer than %1 trials on a side: film more before trusting it.").arg(slow.minimum) : "")
        color: slow.summary.comparable && slow.summary.clear ? (slow.summary.delta < 0 ? Theme.ok : Theme.err) : Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsBody
        wrapMode: Text.WordWrap
    }
    Text {
        objectName: "slowmo-uncertainty"
        Layout.fillWidth: true
        text: qsTr("How exact this is: a trial counts whole camera frames, so it is good to ± one frame (%1 at 240 fps, %2 at 120 fps). Where the screen box sits adds up to one monitor refresh (5 ms at 200 Hz; the top of the screen is drawn first), the same for both apps if you mark the same spot. The PS5 runs GTA at 30 fps, so single presses spread over about 33 ms; the median of %3 or more trials evens that out. A difference is only called when its 95% range excludes zero and it is at least one camera frame. The trials also fill the camera row of the table above and photon-camera.csv for harness.py.")
              .arg(slow.ms(1000 / 240)).arg(slow.ms(1000 / 120)).arg(slow.minimum)
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
}
