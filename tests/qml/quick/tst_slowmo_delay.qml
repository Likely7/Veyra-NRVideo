import QtQuick
import QtTest
import Veyra

// Settings -> Compare with original -> Slow-motion delay test against a
// scripted SlowMoDelay: import, boxes drawn on the preview, an analysis with
// progress and cancel, trial review, manual entry and the two-app result.
// Screenshots go to the working folder.
Item {
    id: root
    width: 760; height: 2400
    Rectangle { anchors.fill: parent; color: Theme.card }
    // Pictures the page shows; any PNG works for the layout.
    property string previewUrl: Qt.resolvedUrl("../../../qml/Veyra/backdrop.png")
    property string stripUrl: Qt.resolvedUrl("../../../qml/Veyra/logo.png")

    function sideData(name) {
        return { videoName: "", preview: "", width: 0, height: 0, declaredFps: 0, fps: 0, fpsOverride: 0, durationSeconds: 0,
                 codec: "", inputRegion: null, screenRegion: null, canAnalyze: false, analyzed: false, warnings: [], trials: [],
                 stats: { count: 0, median: 0, p95: 0 } }
    }

    QtObject {
        id: mock
        property var original: root.sideData("original")
        property var fork: root.sideData("fork")
        property var summary: ({ comparable: false, original: { count: 0 }, fork: { count: 0 } })
        property string busySide: ""
        property string phase: ""
        property real progress: 0
        property string message: ""
        property bool messageIsError: false
        property int minimumTrials: 10
        property var regions: []
        property int analyses: 0
        property int cancels: 0
        property var nudges: []
        property var manual: []
        property var accepts: []
        function importVideo(side, url) {
            const m = Object.assign({}, mock[side])
            m.videoName = "IMG_0042.MOV"; m.preview = root.previewUrl; m.width = 1280; m.height = 720
            m.declaredFps = 30; m.fps = 30; m.durationSeconds = 41.3; m.codec = "hevc"
            m.warnings = ["The file says 30 fps. Phones often save slow motion at a 30 fps playback rate. If you filmed at 240 fps, pick 240 above."]
            mock[side] = m
        }
        function setRegion(side, which, x, y, w, h) {
            regions.push({ side: side, which: which, x: x, y: y, w: w, h: h })
            const m = Object.assign({}, mock[side])
            m[which === "input" ? "inputRegion" : "screenRegion"] = { x: x, y: y, w: w, h: h }
            m.canAnalyze = !!m.inputRegion && !!m.screenRegion
            mock[side] = m
        }
        function setFpsOverride(side, fps) {
            const m = Object.assign({}, mock[side]); m.fpsOverride = fps; m.fps = fps > 0 ? fps : m.declaredFps; m.warnings = []; mock[side] = m
        }
        function analyze(side) { ++analyses; busySide = side; phase = "analyzing"; progress = 0.42; return true }
        function cancel() { ++cancels; busySide = ""; phase = "" }
        function setAccepted(side, index, accepted) { accepts.push([index, accepted]) }
        function nudge(side, index, edge, frames) { nudges.push([index, edge, frames]) }
        function addManual(side, frames, fps) { manual.push([frames, fps]); return true }
        function removeTrial(side, index) { }
        function clearTrials(side) { }
        function openFolder(side) { }
    }

    function trial(i, frames, accepted, reason, method) {
        return { index: i, method: method || "video-auto", videoName: "IMG_0042.MOV", press: 240 + i * 360, response: frames > 0 ? 240 + i * 360 + frames : -1,
                 frames: frames, fps: 240, delayMs: frames / 240 * 1000, frameMs: 1000 / 240, accepted: accepted, reason: reason || "",
                 canNudge: method !== "manual", strip: method === "manual" ? "" : root.stripUrl }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: panel.implicitHeight + 40
        SlowMoDelayPanel {
            id: panel
            x: 26; y: 22
            width: 708
            delay: mock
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
    function save(name) {
        const image = testCase.grabImage(root)
        image.save("slowmo-delay-" + name + ".png")
    }

    TestCase {
        id: testCase
        name: "SlowMoDelay"
        when: windowShown
        function test_flow() {
            verify(!byObjectName(panel, "slowmo-preview").visible, "no preview before a clip")
            verify(!byObjectName(panel, "slowmo-difference").visible, "no difference before both sides")
            root.save("empty")

            mock.importVideo("original", "file:///C:/clip.mov")
            const preview = byObjectName(panel, "slowmo-preview")
            tryCompare(preview, "visible", true)
            verify(byObjectName(panel, "slowmo-fps").visible, "frame rate row after import")
            const analyze = byObjectName(panel, "slowmo-analyze")
            verify(!analyze.enabled, "analyze waits for both boxes")

            // Draw the button box, then the screen box (the page switches to it).
            tryVerify(() => preview.height > 100 && preview.pw > 100, 5000, "preview picture loaded")
            const drawer = byObjectName(panel, "slowmo-drawer")
            mouseDrag(drawer, 60, preview.height * 0.45, 50, 50)
            compare(mock.regions.length, 1)
            compare(mock.regions[0].which, "input")
            compare(panel.marking, "screen")
            mouseDrag(drawer, preview.width * 0.62, preview.height * 0.3, 150, 140)
            compare(mock.regions.length, 2)
            compare(mock.regions[1].which, "screen")
            verify(mock.regions[1].x > 0.5 && mock.regions[1].w > 0.1, "screen box normalized to the picture")
            verify(byObjectName(panel, "slowmo-input-box").visible && byObjectName(panel, "slowmo-screen-box").visible, "both boxes drawn")
            mock.setFpsOverride("original", 240)
            tryCompare(analyze, "enabled", true)
            root.save("boxes")

            mouseClick(analyze)
            compare(mock.analyses, 1)
            verify(panel.busy, "busy while analysing")
            verify(!byObjectName(panel, "slowmo-import").enabled, "no import while analysing")
            root.save("analyzing")
            mouseClick(byObjectName(panel, "slowmo-cancel"))
            compare(mock.cancels, 1)
            verify(!panel.busy, "idle after cancel")

            const o = Object.assign({}, mock.original)
            o.analyzed = true
            o.trials = [root.trial(0, 15, true), root.trial(1, 16, true, "Weak screen change: check the strip"), root.trial(2, 0, false, "No screen change within 600 ms"),
                        root.trial(3, 14, false, "Rejected by you"), root.trial(4, 15, true, "", "manual")]
            o.stats = { count: 3, median: 62.5, p95: 66.4 }
            o.warnings = ["3 accepted trials. At least 10 are needed for a trustworthy median; 20 is better."]
            mock.original = o
            mock.summary = { comparable: true, enough: false, clear: true, delta: -12.5, low: -16.7, high: -8.3, resolutionMs: 4.17,
                             original: { count: 3, median: 62.5, p95: 66.4 }, fork: { count: 12, median: 50.0, p95: 54.2 } }
            mock.message = "5 presses found, 4 with a screen response. Check each strip below and reject any that look wrong."
            wait(300)
            verify(byObjectName(panel, "slowmo-difference").visible, "difference with both sides")
            verify(byObjectName(panel, "slowmo-verdict").text.indexOf("sooner") > 0, "faster verdict")
            verify(byObjectName(panel, "slowmo-verdict").text.indexOf("Fewer than 10") > 0, "too few trials called out")
            root.save("trials")

            Theme.paletteName = "light"
            wait(300)
            root.save("trials-light")
            Theme.paletteName = "classic"

            const add = byObjectName(panel, "slowmo-manual-add")
            flick.contentY = Math.max(0, add.mapToItem(panel, 0, 0).y - 200)
            verify(!add.enabled, "add waits for a frame count")
            byObjectName(panel, "slowmo-manual-frames").text = "14"
            tryCompare(add, "enabled", true)
            mouseClick(add)
            compare(mock.manual.length, 1)
            compare(mock.manual[0][0], 14)
            compare(mock.manual[0][1], 240)
        }
    }
}
