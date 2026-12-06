import QtQuick
import QtTest
import Veyra

// Settings -> Compare with original against a scripted VersionCompare: setup
// rows, the two steps, a run with a countdown, and a finished comparison.
// Screenshots go to the working folder.
Item {
    id: root
    width: 760; height: 1500
    Rectangle { anchors.fill: parent; color: Theme.card }

    QtObject {
        id: mock
        property string state: "idle"
        property string side: ""
        property int elapsedSeconds: 0
        property int countdownSeconds: 0
        property int seconds: 60
        property int startDelay: 10
        property string originalExe: ""
        property bool originalExeValid: false
        property bool originalRunning: false
        property string presentMonPath: ""
        property string presentMonFound: ""
        property bool nvidiaSmiAvailable: true
        property string thisExe: "D:\\VeyraFork\\veyra_qml_ui.exe"
        property string workRoot: "C:\\Users\\cody\\Documents\\Veyra Compare"
        property string sessionFolder: ""
        property var original: ({ measured: false })
        property var fork: ({ measured: false })
        property var results: []
        property var presentModes: ({})
        property string message: ""
        property bool messageIsError: false
        property int activated: 0
        property int launches: 0
        property int originalRuns: 0
        property int forkRuns: 0
        property int stops: 0
        function activate() { ++activated }
        function refreshRunning() { }
        function launchOriginal() { ++launches; originalRunning = true; return true }
        function measureOriginal() { ++originalRuns; state = "countdown"; side = "original"; countdownSeconds = 7; return true }
        function measureThisBuild() { ++forkRuns; state = "collecting"; side = "fork"; elapsedSeconds = 23; return true }
        function stop() { ++stops; state = "idle"; side = "" }
        function newComparison() { original = ({ measured: false }); fork = ({ measured: false }); results = [] }
        function openFolder() { }
        function openReport() { }
        function copyHarnessCommand() { return "" }
        function setOriginalExeUrl(url) { }
        function setPresentMonUrl(url) { }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: panel.implicitHeight + 40
        VersionComparePanel {
            id: panel
            x: 26; y: 22
            width: 708
            compare: mock
        }
    }

    function byObjectName(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        for (const child of item.children || []) {
            const found = byObjectName(child, name)
            if (found) return found
        }
        return null
    }
    function button(rowName, text) {
        const row = byObjectName(panel, rowName)
        return row ? byText(row, text) : null
    }
    function byText(item, text) {
        if (!item) return null
        if (item.text === text && item.visible && item.clicked !== undefined) return item
        for (const child of item.children || []) {
            const found = byText(child, text)
            if (found) return found
        }
        return null
    }
    function dist(samples, mean, p50, p95, p99) { return { samples: samples, mean: mean, p50: p50, p95: p95, p99: p99 } }
    function metric(key, label, unit, better, o, f) {
        const comparable = o.samples > 0 && f.samples > 0
        const out = { key: key, label: label, unit: unit, better: better, comparable: comparable, original: o, fork: f }
        if (comparable) {
            out.delta = { mean: f.mean - o.mean, p50: f.p50 - o.p50, p95: f.p95 - o.p95, p99: f.p99 - o.p99 }
            const v = d => better === "neutral" || Math.abs(d) < 0.05 ? 0 : (d < 0 ? -1 : 1)
            out.verdict = { mean: v(out.delta.mean), p50: v(out.delta.p50), p95: v(out.delta.p95), p99: v(out.delta.p99) }
        }
        return out
    }
    function save(name) {
        const image = testCase.grabImage(root)
        image.save("version-compare-" + name + ".png")
    }

    TestCase {
        id: testCase
        name: "VersionCompare"
        when: windowShown
        function test_flow() {
            verify(mock.activated >= 1, "the page loads the last session when shown")
            verify(root.byObjectName(panel, "compare-empty").visible, "empty state before any run")
            verify(!root.byObjectName(panel, "compare-table").visible, "no table without both sides")
            const open = root.byObjectName(panel, "compare-open-original")
            verify(open !== null && !open.enabled, "open original waits for a path")
            root.save("setup")

            mock.originalExe = "C:\\Program Files\\Veyra\\veyra_qml_ui.exe"
            mock.originalExeValid = true
            mock.presentMonFound = "C:\\Tools\\PresentMon-2.3.0-x64.exe"
            tryCompare(open, "enabled", true)
            mouseClick(open)
            compare(mock.launches, 1)
            const measure = root.byObjectName(panel, "compare-measure-original")
            tryCompare(measure, "enabled", true)
            mouseClick(measure)
            compare(mock.originalRuns, 1)
            verify(!root.byObjectName(panel, "compare-measure-fork").enabled, "one run at a time")
            verify(root.byObjectName(panel, "compare-step-original").hint.indexOf("Starting in 7 s") === 0, "countdown text")
            root.save("countdown")
            mouseClick(root.byObjectName(panel, "compare-stop"))
            compare(mock.stops, 1)

            mouseClick(root.byObjectName(panel, "compare-measure-fork"))
            compare(mock.forkRuns, 1)
            verify(root.byObjectName(panel, "compare-step-fork").hint.indexOf("Measuring 00:23 / 01:00") === 0, "progress text")
            root.save("collecting")
            mock.state = "idle"; mock.side = ""

            mock.original = { measured: true, seconds: 60, presentMon: true }
            mock.fork = { measured: true, seconds: 60, presentMon: true }
            mock.results = [
                metric("presentmon_frame_time_ms", "Frame interval (between presents)", "ms", "neutral", dist(12000, 5.0, 5.0, 5.4, 6.1), dist(12000, 5.0, 5.0, 5.2, 5.6)),
                metric("presentmon_present_api_ms", "Time inside Present", "ms", "lower", dist(12000, 0.42, 0.38, 0.9, 1.4), dist(12000, 0.31, 0.29, 0.6, 0.9)),
                metric("presentmon_until_displayed_ms", "Present to displayed (PresentMon estimate)", "ms", "lower", dist(11980, 8.9, 8.6, 11.2, 13.0), dist(11990, 7.4, 7.1, 9.0, 10.2)),
                metric("presentmon_click_to_photon_ms", "Click to photon (PresentMon)", "ms", "lower", dist(0), dist(0)),
                metric("phone_camera_click_to_photon_ms", "Click to photon (phone camera count)", "ms", "lower", dist(0), dist(0)),
                metric("gpu_utilization_percent", "GPU busy (whole adapter)", "%", "lower", dist(60, 61, 62, 70, 72), dist(60, 54, 55, 63, 66)),
                metric("gpu_sm_clock_mhz", "GPU core clock", "MHz", "neutral", dist(60, 2610, 2610, 2640, 2655), dist(60, 2595, 2595, 2640, 2655)),
                metric("gpu_mem_clock_mhz", "GPU memory clock", "MHz", "neutral", dist(60, 9001, 9001, 9001, 9001), dist(60, 9001, 9001, 9001, 9001)),
                metric("gpu_memory_used_mib", "GPU memory used (whole adapter)", "MiB", "lower", dist(60, 3420, 3420, 3460, 3470), dist(60, 3105, 3104, 3140, 3150)),
                metric("gpu_power_w", "GPU power", "W", "lower", dist(60, 96, 95, 110, 114), dist(60, 88, 87, 101, 105)),
                metric("gpu_temperature_c", "GPU temperature", "°C", "lower", dist(60, 58, 58, 60, 60), dist(60, 57, 57, 59, 59)),
                metric("process_cpu_percent_of_one_core", "CPU (100 = one logical core)", "%", "lower", dist(60, 118, 115, 140, 152), dist(60, 96, 94, 120, 131)),
                metric("process_working_set_mib", "Process memory (working set)", "MiB", "lower", dist(60, 812, 811, 815, 816), dist(60, 640, 640, 642, 643))
            ]
            mock.message = "Comparison ready."
            tryCompare(root.byObjectName(panel, "compare-table"), "visible", true)
            verify(!root.byObjectName(panel, "compare-empty").visible, "empty text hidden with results")
            const summary = root.byObjectName(panel, "compare-summary")
            verify(summary.visible, "summary shown")
            wait(400)
            root.save("results")
            const stat = root.byObjectName(panel, "compare-stat")
            stat.picked("p95")
            compare(panel.stat, "p95")
            wait(200)
            root.save("results-p95")
            mouseClick(root.byObjectName(panel, "compare-new"))
            tryCompare(root.byObjectName(panel, "compare-empty"), "visible", true)
        }
    }
}
