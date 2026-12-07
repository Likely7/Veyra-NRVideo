import QtQuick
import QtTest
import Veyra

// Settings -> Compare with original -> Picture quality against scripted
// VersionCompare and ImageQualityCompare objects: the two grab steps, a
// countdown, a finished comparison with its table, and the viewer (divider
// drag, magnifier pin, zoom). Screenshots go to the working folder.
Item {
    id: root
    width: 760; height: 1700
    Rectangle { anchors.fill: parent; color: Theme.card }

    QtObject {
        id: perf
        property string state: "idle"
        property string sessionFolder: ""
        property string originalExe: "C:\\Program Files\\Veyra\\veyra_qml_ui.exe"
        property bool originalExeValid: true
        property bool originalRunning: false
        property int startDelay: 10
        property int prepared: 0
        function prepareSession() { ++prepared; sessionFolder = "C:\\Users\\cody\\Documents\\Veyra Compare\\2026-12-07_10-00-00"; return sessionFolder }
    }
    QtObject {
        id: mock
        property string state: "idle"
        property string side: ""
        property int countdownSeconds: 0
        property string sessionFolder: ""
        property var original: ({ captured: false })
        property var fork: ({ captured: false })
        property var similarity: ({ available: false })
        property var results: []
        property url originalImage: ""
        property url forkImage: ""
        property url differenceImage: ""
        property var notes: []
        property string message: ""
        property bool messageIsError: false
        property int originalGrabs: 0
        property int forkGrabs: 0
        property string lastSession: ""
        property int lastDelay: -1
        property int cancels: 0
        function captureOriginal(exe, delay, session) { ++originalGrabs; lastSession = session; lastDelay = delay; state = "countdown"; side = "original"; countdownSeconds = 9; return true }
        function captureThisBuild(delay, session) { ++forkGrabs; lastSession = session; state = "capturing"; side = "fork"; return true }
        function cancel() { ++cancels; state = "idle"; side = "" }
        function openFolder() { }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: panel.implicitHeight + 40
        ImageQualityPanel {
            id: panel
            x: 26; y: 22
            width: 708
            compare: perf
            quality: mock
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
    function row(key, label, unit, better, o, f, verdict) {
        return { key: key, label: label, unit: unit, better: better, original: o, fork: f, delta: f - o, verdict: verdict, spreadOriginal: 0.01, spreadFork: 0.01 }
    }
    function save(name) {
        const image = testCase.grabImage(root)
        image.save("image-quality-" + name + ".png")
    }

    TestCase {
        id: testCase
        name: "ImageQuality"
        when: windowShown
        function test_flow() {
            compare(mock.sessionFolder, "", "no session folder before a run: nothing is read")
            verify(root.byObjectName(panel, "iq-empty").visible, "empty state")
            verify(!root.byObjectName(panel, "iq-viewer").visible, "no viewer without both pictures")
            const grabOriginal = root.byObjectName(panel, "iq-grab-original")
            verify(!grabOriginal.enabled, "the original must be running")
            perf.originalRunning = true
            tryCompare(grabOriginal, "enabled", true)
            perf.state = "collecting"
            verify(!grabOriginal.enabled && !root.byObjectName(panel, "iq-grab-fork").enabled, "not during a performance run")
            perf.state = "idle"
            root.save("setup")

            mouseClick(grabOriginal)
            compare(mock.originalGrabs, 1)
            compare(perf.prepared, 1, "the grab asks the performance page for its session")
            compare(mock.lastDelay, 10, "the page's start delay is used")
            verify(mock.lastSession.indexOf("2026-12-07") > 0)
            compare(mock.sessionFolder, perf.sessionFolder, "the session folder is bound")
            verify(root.byObjectName(panel, "iq-step-original").hint.indexOf("Grabbing in 9 s") === 0, "countdown text")
            verify(!root.byObjectName(panel, "iq-grab-fork").enabled, "one grab at a time")
            root.save("countdown")
            mouseClick(root.byObjectName(panel, "iq-cancel"))
            compare(mock.cancels, 1)

            mock.original = { captured: true, width: 2560, height: 1440, steady: true, hdr: false, notes: [] }
            mouseClick(root.byObjectName(panel, "iq-grab-fork"))
            compare(mock.forkGrabs, 1)
            verify(root.byObjectName(panel, "iq-step-fork").hint.indexOf("Grabbing the picture") === 0, "capturing text")
            mock.state = "idle"; mock.side = ""

            mock.fork = { captured: true, width: 2560, height: 1440, steady: true, hdr: false, notes: [] }
            mock.similarity = { available: true, ssim: 0.9712, psnrY: 36.4, psnrRgb: 35.1, maeY: 1.9, changedPercent: 6.3, maxLumaDiff: 48,
                                width: 2558, height: 1439, resized: false, aspectDiffers: false, shiftX: 2, shiftY: -1, alignment: 0.98, aligned: true }
            mock.results = [
                root.row("sharpness", "Sharpness (Laplacian variance)", "", "higher", 412.5, 468.1, -1),
                root.row("edges", "Edge strength (mean gradient)", "lv/px", "higher", 3.91, 4.12, -1),
                root.row("noise", "Noise estimate", "lv", "lower", 1.82, 1.85, 0),
                root.row("mean_luma", "Mean brightness", "lv", "neutral", 92.4, 92.6, 0),
                root.row("contrast", "Contrast (luma std. dev.)", "lv", "neutral", 51.2, 51.0, 0),
                root.row("colourfulness", "Colourfulness", "", "neutral", 38.4, 38.9, 0),
                root.row("clipped_white", "Clipped highlights", "%", "lower", 0.41, 0.62, 1),
                root.row("crushed_black", "Crushed blacks", "%", "lower", 0.0, 0.0, 0)
            ]
            mock.notes = ["This build's picture sits 2 px right and 1 px up of the original's; the pair was cropped to the overlap before comparing."]
            tryCompare(root.byObjectName(panel, "iq-table"), "visible", true)
            verify(!root.byObjectName(panel, "iq-empty").visible)
            compare(root.byObjectName(panel, "iq-ssim").value, "0.9712")
            compare(root.byObjectName(panel, "iq-psnr").value, "36.4 dB")
            compare(root.byObjectName(panel, "iq-alignment").value, "offset 2, -1 px")

            const viewer = root.byObjectName(panel, "iq-viewer")
            tryVerify(() => viewer.visible && viewer.height > 100, 2000, "the viewer is laid out")
            verify(Math.abs(viewer.height - viewer.width * 1439 / 2558) < 1, "the viewer keeps the picture's shape")
            mouseDrag(viewer, viewer.width / 2, viewer.height / 2, -viewer.width / 4, 0)
            verify(Math.abs(panel.split - 0.25) < 0.03, "dragging moves the divider")
            mouseClick(viewer, viewer.width * 0.8, viewer.height * 0.2)
            verify(panel.pinned, "a click pins the magnifier")
            verify(Math.abs(panel.focusX - 0.8) < 0.01 && Math.abs(panel.focusY - 0.2) < 0.01, "pinned where clicked")
            mouseMove(viewer, viewer.width * 0.1, viewer.height * 0.9)
            verify(Math.abs(panel.focusX - 0.8) < 0.01, "a pinned magnifier stays")
            mouseDoubleClickSequence(viewer, viewer.width * 0.5, viewer.height * 0.5)
            verify(!panel.pinned, "double-click follows the pointer again")
            panel.view = "difference"
            root.save("difference")
            panel.view = "swipe"
            panel.zoom = 4
            root.save("results")
        }
    }
}
