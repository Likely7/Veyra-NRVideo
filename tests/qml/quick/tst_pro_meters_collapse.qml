import QtQuick
import QtTest
import Veyra
import VeyraTest 1.0

Item {
    id: fixture
    width: 1280; height: 800

    QtObject {
        id: backend
        property var preferences: ({ proMetersCollapsed: false })
        property var beautyLayers: []
        readonly property bool beautyAnyEnabled: false
        property var beautyDetection: ({ quality: 1, maxFaces: 4, stability: 0.5 })
        property string beautyStatus: ""
        property var nodeTimings: ({})
        property var nrLayers: []
        property var nrParams: ({})
        property var antiAliasLayers: []
        property var effectCatalog: []
        property var chain: []
        property var stageTimings: [
            { label: "输入", ms: 0.2, fraction: 0.01, measured: true, p95: 0.3, color: "#3ddc84" },
            { label: "补帧", ms: 14.4, fraction: 0.43, measured: true, p95: 15.1, color: "#3ddc84" }
        ]
        property var fgBackendChoices: []
        property var gpuMonitorChoices: []
        property var colourParams: ({})
        property var protectionState: ({ enabled: false, regions: [], feather: 2 })
        property var exclusionState: ({ enabled: false, regions: [], feather: 2 })
        property var sourceMetadata: ({})
        property var recordingState: ({ seconds: 0, finishing: false })
        property var runOptions: ["60→30", "自动显示同步"]
        property var frameTimes: [16.6, 16.7, 16.6, 16.7]
        property string sourceSummary: "3840x2160"
        property double sourceFps: 60.0
        property string outputSummary: "3840x2160"
        property string previewSummary: "960x540"
        property var inputSignal: ({})
        property string flowBackend: ""
        property string colorStatus: "HDR10 → HDR10 / PQ"
        property int displayHdr: 1
        property string vrrSummary: "可用"
        property int vrrState: 3
        property double displayRefreshHz: 60.0
        property bool displayChecking: false
        property bool networkActive: false
        property bool networkHolding: false
        property string networkSummary: ""
        property double stageBudgetMs: 33.3
        property bool chainTotalMsKnown: true
        property double chainTotalMs: 14.4
        property bool gpuUtilizationKnown: true
        property double gpuUtilization: 47.0
        property string gpuMonitorName: "RTX 5070"
        property bool submitFpsKnown: true
        property double submitFps: 60.0
        property string submitFpsLabel: "提交"
        property bool scanoutFpsKnown: true
        property double scanoutFps: 59.9
        property string scanoutFpsHint: "真实上屏帧率"
        property bool scanoutLowFpsKnown: true
        property double scanoutLowFps: 51.4
        property string scanoutLowFpsHint: "最慢 1% 均值"
        property bool queuedFramesKnown: true
        property double queuedFrames: 1
        property int skippedFrames: 0
        property string runStatus: "正常"
        property string runStatusDetail: "补帧 2X · VFG (性能优化版)"
        property string runStatusTone: "ok"
        property string currentPresetName: "默认"
        property string sourceTitle: "test.mp4"
        property string sourceKind: "file"
        property string outputText: ""
        property string chainError: ""
        property string fgBackendName: "vfg"
        property string fgProviderText: ""
        property string nrReuseStatus: ""
        property string performanceNotice: ""
        property string protectionDrawShape: ""
        property int nrReuseMode: 0
        property int nodeMode: 0
        property int uiDeviceGeneration: 0
        property bool chainValid: true
        property bool sourceActive: true
        property bool hasSource: true
        property bool paused: false
        property bool recording: false
        property bool fgEnabled: true
        property bool srEnabled: false
        property bool nrEnabled: false
        property bool colorEnabled: false
        property bool hdrEnabled: false
        property bool playbackRateKnown: false
        property double playbackRate: 1.0
        property double durationSeconds: 120.0
        property double positionSeconds: 10.0
        property bool seekable: true
        property bool muted: false
        property double volume: 1.0
        property int multiplier: 2
        property bool canSwitchMode: true
        property bool playlistVisible: false
        property int recheckCount: 0

        function setPreference(k, v) {
            let next = Object.assign({}, preferences)
            next[k] = v
            preferences = next
            return true
        }
        function recheckDisplay() { ++recheckCount }
        function effectAvailability(id) { return { available: true, reason: "" } }
        function observeHdrCoverage(on) {}
        function colourMetadata(id) { return {} }
        function selectedNrLayerIndex() { return -1 }
        function effectParameters(index) { return [] }
        function formatTime(t) { return "0:10" }
        function beginProtectionDraw(s) {}
    }

    ProPage {
        id: page
        property var veyra: backend
        parent: fixture
        width: fixture.width
        height: fixture.height
        visible: true
        enabled: true
        tab: "quality"
    }

    SignalSpy { id: diagSpy; target: page; signalName: "requestDiagnostics" }

    TestCase {
        name: "ProMetersCollapse"
        when: windowShown

        function byObjectName(node, target) {
            if (!node) return null
            if (node.objectName === target) return node
            const kids = node.children || []
            for (let i = 0; i < kids.length; ++i) {
                const hit = byObjectName(kids[i], target)
                if (hit) return hit
            }
            return null
        }

        function init() {
            backend.setPreference("proMetersCollapsed", false)
            page.onboardingActive = false
            diagSpy.clear()
            wait(30)
        }

        function test_signal_tracks_current_input_and_preview() {
            const format = findChild(page, "pro-input-format")
            const audio = findChild(page, "pro-audio-format")
            const total = findChild(page, "pro-total-rate")
            const preview = findChild(page, "pro-preview-size")
            const video = findChild(page, "pro-video-rate")
            verify(format && audio && total && preview && video)
            compare(video.text, "—")
            compare(audio.text, "—")
            backend.inputSignal = {videoCodec:"HEVC", videoRate:"7.20 Mb/s", audioFormat:"AC3 5.1",
                                   audioRate:"448 kb/s", totalRate:"7.65 Mb/s"}
            compare(format.text, "HEVC · 3840×2160 · 60.00")
            compare(video.text, "7.20 Mb/s")
            compare(audio.text, "AC3 5.1 · 448 kb/s")
            verify(total.text.endsWith("7.65 Mb/s"))
            compare(preview.text, "960×540")
            backend.previewSummary = "800x450"
            compare(preview.text, "800×450")
            backend.inputSignal = {videoCodec:"H.264", deinterlaced:true, audioFormat:"AAC 2.0"}
            compare(format.text, "H.264 · 3840×2160 · 60.00i")
            compare(audio.text, "AAC 2.0")
            verify(total.text.endsWith("—"))
            backend.inputSignal = {}
            backend.previewSummary = "960x540"
        }

        function test_network_signal_fits_without_resizing_preview_on_refresh() {
            const card = findChild(page, "pro-signal-card")
            const network = findChild(page, "pro-network-summary")
            backend.networkActive = true
            backend.networkSummary = "Buffer 18.8 s · Download 123.4 MB/s · Reconnects 10"
            tryVerify(() => card.visible && network.height > 0)
            wait(30)
            verify(network.mapToItem(card, 0, network.height).y <= card.height - 4)
            const height = page.videoViewport.height
            backend.networkSummary = "Buffer 2 s"
            wait(30)
            compare(page.videoViewport.height, height)
            backend.networkActive = false
        }

        function test_decoder_time() {
            const original = backend.stageTimings
            try {
                const sample = { label: "Decoder", decoder: "GPU (CUDA)", ms: 1.14, p95: 1.56,
                                 fraction: 0.034, measured: true, color: "#70CEFF" }
                backend.stageTimings = [sample].concat(original)
                tryVerify(() => !!findChild(page, "pro-decoder-ms"))
                const value = findChild(page, "pro-decoder-ms")
                compare(value.text, "1.14 ms")
                verify(value.visible)
                backend.stageTimings = [Object.assign({}, sample, { ms: 2.61, decoder: "CPU Fast" })].concat(original)
                tryCompare(value, "text", "2.61 ms")
            } finally {
                backend.stageTimings = original
            }
            tryVerify(() => !findChild(page, "pro-decoder-ms"))
        }

        function test_toggle_collapse_preserves_orbs_and_expands_video() {
            const expanded = findChild(page, "pro-meters-expanded")
            const compact = findChild(page, "pro-meters-compact")
            const toggle = findChild(page, "pro-meters-toggle")
            const orbs = findChild(page, "pro-compact-perf-orbs")
            const scanout = findChild(page, "pro-compact-fps-scanout")
            const low1 = findChild(page, "pro-compact-fps-low1")
            verify(expanded, "expanded missing")
            verify(compact, "compact missing")
            verify(toggle, "toggle missing")
            verify(orbs, "orbs missing")
            verify(scanout, "scanout missing")
            verify(low1, "low1 missing")

            // Default expanded state.
            verify(expanded.visible)
            verify(!compact.visible)
            verify(toggle.visible)
            const expandedVideoH = page.videoViewport.height
            verify(expanded.height >= 176)
            if (exportTestOutputDirectory && exportTestOutputDirectory.length > 0) {
                wait(150)
                let saved1 = false
                page.grabToImage(function(res) { saved1 = res.saveToFile(exportTestOutputDirectory + "/pro_expanded.png") })
                tryVerify(function() { return saved1 }, 1000)
            }

            // Toggle sits cleanly below vwrap without invading videoArea.
            const togglePos = toggle.mapToItem(page, 0, 0)
            verify(togglePos.y >= page.videoViewport.y + page.videoViewport.height)

            // Click center toggle tab -> collapses to 54px bar with PerfOrbs visible.
            mouseClick(toggle, toggle.width / 2, toggle.height / 2)
            tryVerify(function() { return compact.visible && !expanded.visible }, 400)
            verify(backend.preferences.proMetersCollapsed === true)
            verify(orbs.visible)
            verify(compact.height >= 50 && compact.height <= 60)
            compare(scanout.text, "59.9")
            compare(low1.text, "51.4")
            if (exportTestOutputDirectory && exportTestOutputDirectory.length > 0) {
                wait(250)
                let saved2 = false
                page.grabToImage(function(res) { saved2 = res.saveToFile(exportTestOutputDirectory + "/pro_collapsed.png") })
                tryVerify(function() { return saved2 }, 1000)
            }

            // Video viewport gained > 110 px of vertical height.
            verify(page.videoViewport.height >= expandedVideoH + 110)

            // Clicking the compact PerfOrbs still triggers diagnostics.
            mouseClick(orbs, orbs.width / 2, orbs.height / 2)
            tryCompare(diagSpy, "count", 1, 400)

            // Onboarding temporarily expands full meters without mutating user pref.
            page.onboardingActive = true
            tryVerify(function() { return expanded.visible && !compact.visible && !toggle.visible }, 400)
            page.onboardingActive = false
            tryVerify(function() { return compact.visible && !expanded.visible && toggle.visible }, 400)

            // Click center toggle tab again -> expands back to 3 cards.
            mouseClick(toggle, toggle.width / 2, toggle.height / 2)
            tryVerify(function() { return expanded.visible && !compact.visible }, 400)
            verify(backend.preferences.proMetersCollapsed === false)
            verify(Math.abs(page.videoViewport.height - expandedVideoH) < 1)
        }
    }
}
