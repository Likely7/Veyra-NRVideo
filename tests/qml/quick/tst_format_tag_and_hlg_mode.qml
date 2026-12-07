import QtQuick
import QtQuick.Layouts
import QtTest
import Veyra
import VeyraTest 1.0

Item {
    id: fixture
    width: 1280; height: 800

    QtObject {
        id: backend
        property var preferences: ({ proMetersCollapsed: false, presentScaling: "high", holdCompare: true, autoWindowsHdr: false })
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
        property var stageTimings: []
        property var fgBackendChoices: []
        property var gpuMonitorChoices: []
        property var colourParams: ({})
        property var protectionState: ({ enabled: false, regions: [], feather: 2 })
        property var exclusionState: ({ enabled: false, regions: [], feather: 2 })
        property var sourceMetadata: ({})
        property var recordingState: ({ seconds: 0, finishing: false })
        property var runOptions: []
        property var frameTimes: [16.6]
        property string sourceSummary: "3840x2160"
        property string sourceFormatText: ""
        property double sourceFps: 25.0
        property string outputSummary: "3840x2160"
        property string flowBackend: ""
        property string colorStatus: "SDR"
        property string fileColorSource: "fallback"
        property int iptvHlgMode: 0
        property int displayHdr: 0
        property int hdrOutputMode: 0
        property int compareMode: 0
        property bool compareBase: false
        property int aspectMode: 0
        property int adaptivePreservation: 87
        property int adaptiveZoom: 0
        property bool captureForceSdr: false
        property bool hdrCurve: false
        property double viewZoom: 1.0
        property double viewPanX: 0.5
        property double viewPanY: 0.5
        property string vrrSummary: ""
        property int vrrState: 0
        property double displayRefreshHz: 60.0
        property bool displayChecking: false
        property bool networkActive: true
        property bool networkHolding: false
        property string networkSummary: ""
        property double stageBudgetMs: 40.0
        property bool chainTotalMsKnown: false
        property double chainTotalMs: 0
        property bool gpuUtilizationKnown: false
        property double gpuUtilization: 0
        property string gpuMonitorName: ""
        property bool submitFpsKnown: false
        property double submitFps: 0
        property string submitFpsLabel: "Submit"
        property bool scanoutFpsKnown: false
        property double scanoutFps: 0
        property string scanoutFpsHint: ""
        property bool scanoutLowFpsKnown: false
        property double scanoutLowFps: 0
        property string scanoutLowFpsHint: ""
        property bool queuedFramesKnown: false
        property double queuedFrames: 0
        property int skippedFrames: 0
        property string runStatus: ""
        property string runStatusDetail: ""
        property string runStatusTone: "ok"
        property string currentPresetName: "Default"
        property string sourceTitle: "Network video · 239.253.254.122"
        property string sourceKind: "network"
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
        property bool openingSource: false
        property bool captureEnhancementLoading: false
        property bool paused: false
        property bool recording: false
        property bool fgEnabled: false
        property bool srEnabled: false
        property bool nrEnabled: false
        property bool colorEnabled: false
        property bool hdrEnabled: false
        property bool playbackRateKnown: false
        property double playbackRate: 1.0
        property double durationSeconds: 0.0
        property double positionSeconds: 0.0
        property bool seekable: false
        property bool muted: false
        property double volume: 1.0
        property int multiplier: 1
        property bool canSwitchMode: true
        property bool playlistVisible: false
        property bool replayEnabled: false
        function setPreference(k, v) {
            let next = Object.assign({}, preferences)
            next[k] = v
            preferences = next
            return true
        }
        function recheckDisplay() {}
        function effectAvailability(id) { return { available: true, reason: "" } }
        function observeHdrCoverage(on) {}
        function colourMetadata(id) { return {} }
        function selectedNrLayerIndex() { return -1 }
        function effectParameters(index) { return [] }
        function formatTime(t) { return "0:00" }
        function beginProtectionDraw(s) {}
        function applyQuickCropPreset(id) {}
    }

    ProPage {
        id: page
        property var veyra: backend
        parent: fixture
        width: fixture.width
        height: fixture.height
        visible: true
        enabled: true
        tab: "display"
    }

    // Standalone RowLayout reproducing ProPage.qml's formatTag constraints
    // across fonts whose advance widths have fractional parts < 0.5 px.
    RowLayout {
        id: tagRow
        width: 500
        height: 32
        spacing: 8
        VTag {
            id: probeTag
            elideText: true
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: implicitWidth
            Layout.maximumWidth: implicitWidth
        }
        Item { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 0 }
    }

    TestCase {
        name: "FormatTagAndHlgMode"
        when: windowShown

        function firstText(item) {
            if (!item) return null
            const kids = item.children || []
            for (let i = 0; i < kids.length; ++i) {
                if (kids[i].truncated !== undefined) return kids[i]
            }
            return null
        }

        function test_vtag_ceils_fractional_advance_without_spurious_elide() {
            const label = firstText(probeTag)
            verify(label !== null, "VTag inner Text missing")
            const families = ["Microsoft YaHei UI", "Segoe UI", "Noto Sans SC", "Tahoma"]
            const samples = ["2160p25 · SDR", "2160p25 · HLG", "1080p60 · SDR", "Output 3840×2160"]
            for (const fam of families) {
                label.font.family = fam
                for (const sample of samples) {
                    tagRow.width = 500
                    probeTag.text = "Not open"
                    tryCompare(probeTag, "width", probeTag.implicitWidth, 400)
                    probeTag.text = sample
                    tryCompare(probeTag, "width", probeTag.implicitWidth, 400)
                    compare(probeTag.implicitWidth, Math.ceil(probeTag.implicitWidth),
                        "VTag implicitWidth must be integer-ceiled for " + fam + " / " + sample)
                    verify(!probeTag.truncated,
                        "Spurious truncation for " + fam + " / " + sample
                        + " (w=" + probeTag.width + " imp=" + probeTag.implicitWidth + ")")
                    verify(probeTag.width >= probeTag.implicitWidth)

                    // Genuine constraint must still elide cleanly and recover on widen.
                    tagRow.width = 50
                    tryVerify(function() { return probeTag.truncated }, 400,
                        "Expected genuine truncation at 50px for " + fam + " / " + sample)
                    tagRow.width = 500
                    tryVerify(function() { return !probeTag.truncated && probeTag.width >= probeTag.implicitWidth }, 400,
                        "Failed to clear truncation after widening for " + fam + " / " + sample)
                }
            }
        }

        function test_pro_header_format_tag_stays_untruncated() {
            const info = findChild(page, "pro-source-info")
            const fmtTag = findChild(page, "pro-format-tag")
            const outTag = findChild(page, "pro-output-summary")
            verify(info !== null, "pro-source-info missing")
            verify(fmtTag !== null, "pro-format-tag missing")
            verify(outTag !== null, "pro-output-summary missing")

            backend.openingSource = true
            backend.sourceFormatText = ""
            wait(20)
            backend.sourceFormatText = "2160p25 · SDR"
            backend.openingSource = false
            tryCompare(fmtTag, "width", fmtTag.implicitWidth, 400)

            const widths = [900, 972, 1080, 1200, 1280, 1440, 1600]
            for (const w of widths) {
                fixture.width = w
                tryVerify(function() { return !fmtTag.truncated }, 400,
                    "pro-format-tag truncated at width=" + w
                    + " (w=" + fmtTag.width + " imp=" + fmtTag.implicitWidth + ")")
            }

            // Longer capture/HDR format tag: whenever space allows (or whenever
            // outputTag decides to show), formatTag must not be squeezed into elision.
            backend.sourceFormatText = "2160p59.94 · YUY2 · HDR10"
            for (const w of [900, 1150, 1200, 1280, 1440, 1600]) {
                fixture.width = w
                wait(25)
                const fitsBesideSourceFloor = info.width >= 164 + fmtTag.implicitWidth + 16
                if (fitsBesideSourceFloor || outTag.visible) {
                    tryVerify(function() { return !fmtTag.truncated }, 400,
                        "long pro-format-tag truncated at width=" + w
                        + " (infoW=" + info.width + " w=" + fmtTag.width
                        + " imp=" + fmtTag.implicitWidth + " outVis=" + outTag.visible + ")")
                }
            }
        }

        function test_iptv_hlg_mode_three_level_segmented_control() {
            fixture.width = 1280
            page.tab = "display"
            wait(40)
            const seg = findChild(page, "iptv-hlg-mode")
            verify(seg !== null, "iptv-hlg-mode VSeg missing")
            compare(seg.options.length, 3)
            compare(seg.options[0].id, "0")
            compare(seg.options[1].id, "1")
            compare(seg.options[2].id, "2")
            compare(seg.current, "0")

            seg.picked("1")
            compare(backend.iptvHlgMode, 1)
            compare(seg.current, "1")

            seg.picked("2")
            compare(backend.iptvHlgMode, 2)
            compare(seg.current, "2")

            seg.picked("0")
            compare(backend.iptvHlgMode, 0)
            compare(seg.current, "0")
        }
    }
}
