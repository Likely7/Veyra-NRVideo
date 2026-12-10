import QtQuick
import QtTest
import Veyra

// The fullscreen performance panel (Home quick panel) and its live rows.
Item {
    id: root
    width: 1280; height: 800

    QtObject {
        id: veyra
        property bool hasSource: true
        property bool isCapture: true
        property string sourceKind: "capture"
        property int compareMode: 0
        property bool running: true
        property bool paused: false
        property bool applying: false
        property bool sdkSubmit: false
        readonly property string submitFpsLabel: sdkSubmit ? qsTr("SDK 提交", "fps") : qsTr("提交", "fps")
        property bool submitFpsKnown: true
        property double submitFps: 119.9
        property bool scanoutFpsKnown: true
        property double scanoutFps: 119.8
        property string scanoutFpsHint: ""
        property bool scanoutLowFpsKnown: true
        property double scanoutLowFps: 101.2
        property string scanoutLowFpsHint: ""
        property double captureFps: 59.9
        property int contentRate: 0
        property bool fgEnabled: true
        property bool fgActive: true
        property string fgBackendName: "dlss"
        property int fgMultiplier: 2
        property string fgEffectiveBadge: ""
        property bool chainTotalMsKnown: true
        property double chainTotalMs: 6.0
        property double stageBudgetMs: 16.7
        property int nvidiaLowLatency: 1
        property bool nvidiaLowLatencyAvailable: true
        property bool nvidiaLowLatencyActive: true
        property string presentationStatus: ""
        property bool gpuUtilizationKnown: true
        property double gpuUtilization: 47
        property string gpuMonitorName: "RTX 5070"
        property string runStatus: ""
        property var stageTimings: [{ label: "补帧", ms: 4.1, p95: 4.6, measured: true }]
        property var cpuTimings: [{ label: "提交", ms: 0.4, p95: 0.6, measured: true }]
        function logUi(category, text) {}
    }

    // Stands in for the player: it must keep the keyboard while the panel is used.
    Item {
        id: keySink
        anchors.fill: parent
        focus: true
        property var keys: []
        Keys.onPressed: event => { keys = keys.concat([event.key]); event.accepted = true }
    }

    FullscreenTimingPanel {
        id: hud
        expanded: false
        x: 20; y: 20
        width: 330
        maximumHeight: 700
    }
    TextMetrics { id: narrowGlyphs; font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall; text: "iiiiiiiiii" }
    TextMetrics { id: wideGlyphs; font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall; text: "WWWWWWWWWW" }
    SignalSpy { id: closeSpy; target: hud; signalName: "closeRequested" }

    TestCase {
        name: "FullscreenTimingPanel"
        when: windowShown

        function init() {
            veyra.sdkSubmit = false
            veyra.isCapture = true; veyra.sourceKind = "capture"; veyra.compareMode = 0
            veyra.running = true; veyra.applying = false
            veyra.submitFpsKnown = true; veyra.submitFps = 119.9
            veyra.captureFps = 59.9; veyra.contentRate = 0
            veyra.fgEnabled = true; veyra.fgActive = true; veyra.fgBackendName = "dlss"
            veyra.fgMultiplier = 2; veyra.fgEffectiveBadge = ""
            veyra.chainTotalMsKnown = true; veyra.chainTotalMs = 6.0; veyra.stageBudgetMs = 16.7
            veyra.nvidiaLowLatency = 1; veyra.nvidiaLowLatencyAvailable = true; veyra.nvidiaLowLatencyActive = true
            veyra.presentationStatus = ""
            hud.expanded = false; hud.width = 330
            keySink.keys = []
            keySink.forceActiveFocus()
            closeSpy.clear()
        }
        function cleanup() { testLanguage.use("zh-CN") }

        function row(name) {
            const item = findChild(hud, name)
            verify(item !== null, name)
            return item
        }
        function value(name) { return row(name).valueItem.text }
        // Theme.t2 is a fractional Qt.rgba: compare channels, not the exact value.
        function sameColor(a, b) {
            const x = Qt.color(a), y = Qt.color(b)
            return Math.abs(x.r - y.r) < 0.01 && Math.abs(x.g - y.g) < 0.01
                && Math.abs(x.b - y.b) < 0.01 && Math.abs(x.a - y.a) < 0.01
        }

        function test_cover_contract() {
            compare(hud.videoCover, true)
            compare(hud.coverRadius, hud.radius)
            verify(hud.radius > 0)
        }

        // The submitted rate is labelled as submitted, a bare number, never a refresh rate.
        function test_submitted_is_labelled_submitted() {
            compare(row("hud-submit").labelItem.text, qsTr("提交", "fps"))
            compare(value("hud-submit"), "119.9")
            veyra.sdkSubmit = true
            compare(row("hud-submit").labelItem.text, qsTr("SDK 提交", "fps"))
            veyra.submitFpsKnown = false
            compare(value("hud-submit"), "—")
        }

        function test_capture_and_dedup_rows() {
            verify(row("hud-capture").visible)
            compare(value("hud-capture"), "59.9")
            veyra.captureFps = 0
            compare(value("hud-capture"), "—")
            compare(value("hud-dedup"), qsTr("关"))
            veyra.contentRate = 2
            compare(value("hud-dedup"), qsTr("自动"))
            veyra.contentRate = 5
            compare(value("hud-dedup"), "60→30")
            veyra.contentRate = 6
            compare(value("hud-dedup"), "60→30 · " + qsTr("固定"))
            // A stream or screen source has no capture callback rate, but is deduplicated.
            veyra.sourceKind = "ps5"
            verify(!row("hud-capture").visible)
            verify(row("hud-dedup").visible)
            veyra.isCapture = false; veyra.sourceKind = "file"
            verify(!row("hud-capture").visible)
            verify(!row("hud-dedup").visible)
        }

        function test_frame_generation_row() {
            compare(value("hud-fg"), "DLSS 2X")
            verify(sameColor(row("hud-fg").valueItem.color, Theme.t1))
            verify(!findChild(hud, "hud-fg-note").visible)
            veyra.fgBackendName = "amdfrc"; veyra.fgMultiplier = 4
            compare(value("hud-fg"), "AMD FRC 4X")
            veyra.fgEffectiveBadge = "最近一组送显 3/4 张生成帧"
            verify(sameColor(row("hud-fg").valueItem.color, Theme.warn))
            verify(findChild(hud, "hud-fg-note").visible)
            compare(findChild(hud, "hud-fg-note").text, veyra.fgEffectiveBadge)
            veyra.fgEffectiveBadge = ""; veyra.fgActive = false
            compare(findChild(hud, "hud-fg-note").text, qsTr("未生效"))
            // Still applying: not reported as failing.
            veyra.applying = true
            verify(!findChild(hud, "hud-fg-note").visible)
            // Compare pauses it, whatever the engine's window still counts.
            veyra.applying = false; veyra.fgActive = true; veyra.compareMode = 2
            compare(findChild(hud, "hud-fg-note").text, qsTr("对比时补帧暂停，关闭对比后恢复"))
            verify(sameColor(row("hud-fg").valueItem.color, Theme.warn))
            // A still image never runs it, so nothing resumes when compare is off.
            veyra.sourceKind = "image"; veyra.fgActive = false
            compare(findChild(hud, "hud-fg-note").text, qsTr("未生效"))
            veyra.sourceKind = "capture"; veyra.fgActive = true; veyra.compareMode = 0
            verify(!findChild(hud, "hud-fg-note").visible)
            veyra.fgEnabled = false
            compare(value("hud-fg"), qsTr("关"))
            verify(sameColor(row("hud-fg").valueItem.color, Theme.t2))
            verify(!findChild(hud, "hud-fg-note").visible)
        }

        function test_total_against_budget_data() {
            return [
                { tag: "ok", ms: 6.0, tone: "ok" },
                { tag: "warn", ms: 12.5, tone: "warn" },
                { tag: "err", ms: 17.0, tone: "err" }
            ]
        }
        function test_total_against_budget(data) {
            veyra.chainTotalMs = data.ms
            compare(value("hud-total"), data.ms.toFixed(1) + " / 16.7 ms")
            verify(sameColor(row("hud-total").valueItem.color, Theme[data.tone]), data.tone)
        }

        function test_total_unknown_is_neutral() {
            veyra.chainTotalMsKnown = false
            compare(value("hud-total"), "—")
            verify(sameColor(row("hud-total").valueItem.color, Theme.t2))
            veyra.chainTotalMsKnown = true; veyra.stageBudgetMs = 0
            compare(value("hud-total"), "6.0 / — ms")
            verify(sameColor(row("hud-total").valueItem.color, Theme.t2))
        }

        function test_nvidia_low_latency_row() {
            verify(row("hud-low-latency").visible)
            compare(value("hud-low-latency"), qsTr("开"))
            verify(sameColor(row("hud-low-latency").valueItem.color, Theme.t1))
            // Requested, but the presenter runs without it (XeSS, or Reflex failed).
            veyra.nvidiaLowLatencyActive = false
            veyra.presentationStatus = "reason"
            compare(value("hud-low-latency"), qsTr("未生效"))
            verify(sameColor(row("hud-low-latency").valueItem.color, Theme.warn))
            compare(row("hud-low-latency").tip, "reason")
            veyra.applying = true
            compare(value("hud-low-latency"), qsTr("开"))
            veyra.applying = false
            veyra.nvidiaLowLatency = 0
            compare(value("hud-low-latency"), qsTr("关"))
            veyra.nvidiaLowLatencyAvailable = false
            verify(!row("hud-low-latency").visible)
        }

        function test_close_names_the_home_key() {
            const close = findChild(hud, "timing-panel-close")
            compare(close.text, qsTr("%1 关闭").arg("Home"))
            mouseClick(close)
            compare(closeSpy.count, 1)
        }

        // The enhancement hotkeys keep working: clicking the panel never takes keyboard focus.
        function test_clicks_keep_the_keyboard() {
            verify(keySink.activeFocus)
            mouseClick(findChild(hud, "timing-panel-expand"))
            compare(hud.expanded, true)
            verify(keySink.activeFocus, "the expand button took focus")
            mouseClick(row("hud-total"))
            verify(keySink.activeFocus, "a row took focus")
            keyClick(Qt.Key_Right)
            keyClick(Qt.Key_Space)
            compare(keySink.keys, [Qt.Key_Right, Qt.Key_Space])
            mouseClick(findChild(hud, "timing-panel-close"))
            verify(keySink.activeFocus, "the close button took focus")
        }

        // Every visible single-line text in the panel, header buttons included.
        function truncatedTexts(item, out) {
            if (!item || item.visible === false) return out
            if (item.truncated === true) out.push(item.text + " w=" + Math.round(item.width) + " iw=" + Math.round(item.implicitWidth) + " font=" + item.font.family)
            const kids = item.children || []
            for (let i = 0; i < kids.length; ++i) truncatedTexts(kids[i], out)
            return out
        }
        function worstCase() {
            veyra.submitFps = 239.9; veyra.captureFps = 119.9; veyra.contentRate = 6
            veyra.fgBackendName = "amdfrc"; veyra.fgMultiplier = 4
            veyra.fgEffectiveBadge = qsTr("最近一组送显 %1/%2 张生成帧").arg(3).arg(4)
            veyra.chainTotalMs = 123.4; veyra.stageBudgetMs = 16.7
            veyra.nvidiaLowLatency = 1
        }
        // Offscreen Qt without a font directory draws every glyph as an em-wide box:
        // widths then say nothing about the real layout (set QT_QPA_FONTDIR, as
        // scripts/acceptance/export-page-tests.py does).
        function needFonts() {
            if (Math.abs(narrowGlyphs.width - wideGlyphs.width) < 1)
                skip("no real fonts in this offscreen run; set QT_QPA_FONTDIR")
        }
        function test_no_clipping_data() {
            const out = []
            for (const lang of ["zh-CN", "en", "de", "ru"])
                for (const sdk of [false, true])
                    out.push({ tag: lang + (sdk ? " sdk" : ""), lang: lang, sdk: sdk })
            return out
        }
        // The panel's fullscreen width (Main.qml: min(330, ...)), longest values.
        function test_no_clipping(data) {
            needFonts()
            verify(testLanguage.use(data.lang), data.lang)
            worstCase()
            veyra.sdkSubmit = data.sdk
            hud.expanded = false
            waitForRendering(hud)
            compare(truncatedTexts(hud, []), [])
            const note = findChild(hud, "hud-fg-note")
            verify(note.visible)
            verify(note.lineCount <= 2, "badge lines " + note.lineCount)
            verify(hud.height < hud.maximumHeight, "panel scrolls when collapsed")
            for (const name of ["hud-submit", "hud-scanout", "hud-low", "hud-capture", "hud-dedup", "hud-fg", "hud-total", "hud-low-latency"]) {
                const r = row(name)
                // Label and value never overlap and stay inside the panel.
                verify(r.labelItem.x + r.labelItem.width <= r.valueItem.x, name + " overlap")
                verify(r.mapToItem(hud, r.valueItem.x + r.valueItem.width, 0).x <= hud.width - 11, name + " outside")
            }
        }

        // Narrow video areas (Main.qml floor 180 px): rows may elide but never overlap or spill.
        function test_narrow_layout_holds() {
            needFonts()
            verify(testLanguage.use("de"))
            worstCase()
            hud.expanded = true
            waitForRendering(hud)
            verify(findChild(hud, "hud-orbs").visible, "the orbs fit the normal 330 px panel")
            hud.width = 180
            waitForRendering(hud)
            verify(!findChild(hud, "hud-orbs").visible, "the orbs step aside in a 180 px panel")
            for (const name of ["hud-submit", "hud-fg", "hud-total", "hud-low-latency"]) {
                const r = row(name)
                verify(r.labelItem.x + r.labelItem.width <= r.valueItem.x + 0.5, name + " overlap")
                verify(r.mapToItem(hud, r.valueItem.x + r.valueItem.width, 0).x <= hud.width - 11 + 0.5,
                       name + " outside: row w=" + r.width + " in a " + hud.width + " px panel")
            }
            const close = findChild(hud, "timing-panel-close")
            verify(close.mapToItem(hud, close.width, 0).x <= hud.width - 11 + 0.5, "close button outside")
        }
    }
}
