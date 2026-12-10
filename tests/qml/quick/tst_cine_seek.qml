import QtQuick
import QtQuick.Window
import QtTest
import Veyra

Item {
    id: root
    width: 1000; height: 650
    QtObject {
        id: veyra
        property bool hasSource: false
        property bool isCapture: false
        property bool running: false
        property bool paused: true
        property bool failed: false
        property bool captureRecovering: false
        property real duration: 100
        property real progress: .3
        property real volume: .5
        readonly property real maximumVolume: 3
        property real playbackRate: 1
        property int previewRotation: 0
        property int thumbnailGeneration: 0
        property string sourceName: "Seek fixture"
        property string sourceSummary: "4K 60fps"
        property string positionText: "0:30"
        property string durationText: "1:40"
        property string currentPresetName: ""
        property int subtitlePrimary: -1
        property int selectedAudioTrack: -1
        property var presets: []
        property var subtitleTracks: []
        property var audioTracks: []
        property var seeks: []
        property var relativeSeeks: []
        property var stopRequests: []
        property var ps5: ({canEndStream:false, ending:false})
        property var liveTimeshift: ({enabled: false, available: false, start: 0, end: 0})
        readonly property bool timelineSeekable: !isCapture && (duration > 0 || liveTimeshift.available)
        function timelineSeconds(fraction) {
            return liveTimeshift.available ? liveTimeshift.start + fraction * (liveTimeshift.end - liveTimeshift.start)
                                           : duration * fraction
        }
        function returnToLive() { seekTo(liveTimeshift.end) }
        function seekTo(seconds) { seeks = seeks.concat([seconds]) }
        function seekBy(seconds) { relativeSeeks = relativeSeeks.concat([seconds]); seekTo(duration * progress + seconds) }
        function ps5EndStream(standby) { stopRequests = stopRequests.concat([standby]); return true }
        function stopPlayback() { stopRequests = stopRequests.concat([false]) }
        function formatTime(seconds) { return String(Math.floor(seconds)) }
        function logUi(category, text) {}
        function setWindowMask(window, rect) {}
        // Live capture enhancement controls: the bar calls the hotkey actions.
        property bool fgEnabled: true
        property int fgMultiplier: 2
        property var fgMultiplierChoices: [{id:"2",label:"2X"},{id:"3",label:"3X"},{id:"4",label:"4X"}]
        property bool srEnabled: false
        property var calls: []
        function toggleFgHotkey() { calls = calls.concat(["fg"]); return true }
        function toggleSrHotkey() { calls = calls.concat(["sr"]); return true }
        function cycleFgMultiplier() { calls = calls.concat(["cycle"]); return true }
        function pickFgMultiplier(m) { calls = calls.concat(["pick" + m]); return true }
    }
    CineBar { id: bar; x: 50; y: 220; width: 840; height: bar.implicitHeight }
    Window { id: wideHost; width: 1920; height: 1080 }
    FullscreenBar { id: fullscreenBar; owner: wideHost; shown: false; pictureBottom: wideHost.height }
    Shortcut { sequence: "Right"; onActivated: veyra.seekBy(5) }
    TextMetrics { id: narrowGlyphs; font.family: Theme.fontUi; font.pixelSize: 12; text: "iiiiiiiiii" }
    TextMetrics { id: wideGlyphs; font.family: Theme.fontUi; font.pixelSize: 12; text: "WWWWWWWWWW" }
    SignalSpy { id: moveSpy; target: bar; signalName: "requestMove" }
    SignalSpy { id: hideSpy; target: bar; signalName: "requestHide" }
    SignalSpy { id: dialogSpy; target: bar; signalName: "requestDialog" }
    TestCase {
        name: "CinemaSeek"
        when: windowShown
        function init() {
            root.width = 1000
            root.Window.window.width = 1000
            root.Window.window.height = 650
            root.Window.window.requestActivate()
            veyra.seeks = []; veyra.duration = 100; veyra.isCapture = false
            veyra.relativeSeeks = []; veyra.stopRequests = []
            veyra.ps5 = {canEndStream:false, ending:false}
            veyra.hasSource = false
            veyra.currentPresetName = ""
            veyra.sourceName = "Seek fixture"
            veyra.positionText = "0:30"
            veyra.durationText = "1:40"
            veyra.liveTimeshift = {enabled: false, available: false, start: 0, end: 0}
            veyra.fgEnabled = true; veyra.fgMultiplier = 2; veyra.srEnabled = false; veyra.calls = []
            veyra.fgMultiplierChoices = [{id:"2",label:"2X"},{id:"3",label:"3X"},{id:"4",label:"4X"}]
            bar.controllerPanelAvailable = false
            bar.width = 840
            bar.fullscreen = true
            bar.hasTimeline = Qt.binding(() => veyra.timelineSeekable)
            fullscreenBar.cinema = false
            wideHost.width = 1920
            wideHost.height = 1080
            moveSpy.clear()
            hideSpy.clear()
            dialogSpy.clear()
        }
        function transportModes() {
            return [{tag:"fullscreen",full:true},{tag:"windowed",full:false}]
        }
        function glyphButton(item, glyph) {
            if (item.glyph === glyph) return item
            const children = item.children || []
            for (let i = 0; i < children.length; ++i) {
                const found = glyphButton(children[i], glyph)
                if (found) return found
            }
            return null
        }
        function test_ps5_stop_opens_choice_without_power_data() { return transportModes() }
        function test_ps5_stop_opens_choice_without_power(data) {
            bar.fullscreen = data.full
            const stop = findChild(bar, "ps5-end-stream")
            const forward = glyphButton(bar, "fwd10")
            verify(stop && forward)
            veyra.ps5 = {canEndStream:true, ending:false}
            tryCompare(stop, "visible", true)
            verify(stop.enabled)
            verify(!forward.visible, "The stop control replaces the forward transport slot")
            waitForPolish(bar); wait(30)
            mouseClick(stop, stop.width / 2, stop.height / 2)
            compare(dialogSpy.count, 1)
            compare(dialogSpy.signalArguments[0][0], "ps5-stop")
            compare(veyra.stopRequests.length, 0, "Opening the choice must not disconnect or send a power command")
            compare(veyra.relativeSeeks.length, 0)
            compare(moveSpy.count, 0, "Clicking the stop control must not move the window")
        }
        function test_ps5_ending_stays_visible_but_disabled_data() { return transportModes() }
        function test_ps5_ending_stays_visible_but_disabled(data) {
            bar.fullscreen = data.full
            veyra.ps5 = {canEndStream:false, ending:true}
            const stop = findChild(bar, "ps5-end-stream")
            verify(stop)
            tryCompare(stop, "visible", true)
            verify(!stop.enabled)
            verify(!glyphButton(bar, "fwd10").visible)
            waitForPolish(bar); wait(30)
            mouseClick(stop, stop.width / 2, stop.height / 2)
            compare(dialogSpy.count, 0)
            compare(veyra.stopRequests.length, 0)
            compare(veyra.relativeSeeks.length, 0)
        }
        function test_no_ps5_restores_transport_and_seek_data() { return transportModes() }
        function test_no_ps5_restores_transport_and_seek(data) {
            bar.fullscreen = data.full
            const stop = findChild(bar, "ps5-end-stream")
            const forward = glyphButton(bar, "fwd10")
            verify(stop && forward)
            veyra.ps5 = {canEndStream:true, ending:false}
            tryCompare(stop, "visible", true)
            veyra.ps5 = {canEndStream:false, ending:false}
            tryCompare(stop, "visible", false)
            verify(forward.visible)
            waitForPolish(bar); wait(30)
            mouseClick(forward, forward.width / 2, forward.height / 2)
            compare(veyra.relativeSeeks.length, 1)
            compare(veyra.relativeSeeks[0], 10)
            const rail = findChild(bar, "cine-seek")
            mouseClick(rail, rail.width * .6, rail.height / 2)
            fuzzyCompare(veyra.seeks[veyra.seeks.length-1], 60, 1)
            compare(dialogSpy.count, 0)
            compare(veyra.stopRequests.length, 0)
        }
        function test_unified_floating_island_geometry_data() {
            return [
                {tag: "full-file-1920", width: 1920, capture:false, timeshift:false, cinema:false, expW:960, expH:64},
                {tag: "full-file-1280", width: 1280, capture:false, timeshift:false, cinema:false, expW:691, expH:64},
                {tag: "full-file-768",  width: 768,  capture:false, timeshift:false, cinema:false, expW:640, expH:64},
                {tag: "full-capture",   width: 1920, capture:true,  timeshift:false, cinema:false, expW:720, expH:48},
                {tag: "full-timeshift", width: 1920, capture:false, timeshift:true,  cinema:false, expW:960, expH:64},
                {tag: "min-file-1280",  width: 1280, capture:false, timeshift:false, cinema:true,  expW:840, expH:64},
                {tag: "min-file-700",   width: 700,  capture:false, timeshift:false, cinema:true,  expW:668, expH:64},
                {tag: "min-portrait",   width: 400,  capture:false, timeshift:false, cinema:true,  expW:368, expH:64},
                {tag: "min-capture",    width: 1280, capture:true,  timeshift:false, cinema:true,  expW:680, expH:48}
            ]
        }
        function test_unified_floating_island_geometry(data) {
            wideHost.width = data.width
            veyra.isCapture = data.capture
            veyra.duration = data.timeshift ? 0 : 100
            veyra.liveTimeshift = {enabled:data.timeshift, available:data.timeshift, start:10, end:70}
            fullscreenBar.cinema = data.cinema
            compare(fullscreenBar.barWidth, data.expW)
            compare(fullscreenBar.barHeight, data.expH)
            compare(fullscreenBar.width, data.expW)
            compare(fullscreenBar.visible, false, "The hidden bar must not place an overlay over video")
            // Minimal floats 14px inside pictureBottom; fullscreen floats 20px above screen bottom.
            const expectedY = wideHost.y + wideHost.height - fullscreenBar.height - (data.cinema ? 14 : 20)
            compare(fullscreenBar.y, expectedY)
        }
        function test_unified_timeline_seeks_precisely_and_keeps_keyboard_shortcut() {
            bar.width = 960
            bar.fullscreen = true
            veyra.duration = 3 * 3600
            veyra.positionText = "0:54:00"
            veyra.durationText = "3:00:00"
            verify(waitForRendering(bar))
            const rail = findChild(bar, "cine-seek")
            tryVerify(function() { return rail.width > bar.width * .78 }, 500,
                      "Seek rail uses " + rail.width + " of " + bar.width + " pixels")
            compare(bar.implicitHeight, 64)
            const y = rail.height / 2
            mousePress(rail, rail.width * .15, y)
            verify(bar.interacting)
            mouseMove(rail, rail.width * .75, y, 20)
            mouseRelease(rail, rail.width * .75, y)
            verify(!bar.interacting)
            fuzzyCompare(veyra.seeks[veyra.seeks.length - 1], 8100, veyra.duration / rail.width)
            const count = veyra.seeks.length
            keyClick(Qt.Key_Right)
            tryVerify(function() { return veyra.seeks.length === count + 1 })
            compare(veyra.seeks[veyra.seeks.length - 1], 3245)
        }
        function test_controls_and_more_button_fit_cleanly_data() {
            const longPreset = "Long custom preset name ".repeat(8)
            return [
                {tag:"minimal-840", width:840, full:false, capture:false, preset:"自定义"},
                {tag:"minimal-400", width:400, full:false, capture:false, preset:longPreset},
                {tag:"full-960",    width:960, full:true,  capture:false, preset:longPreset},
                {tag:"full-capture",width:720, full:true,  capture:true,  preset:longPreset}
            ]
        }
        function test_controls_and_more_button_fit_cleanly(data) {
            bar.width = data.width
            bar.fullscreen = data.full
            veyra.hasSource = true
            veyra.isCapture = data.capture
            veyra.currentPresetName = data.preset
            verify(waitForRendering(bar))
            const more = findChild(bar, "cine-more")
            const fullBtn = findChild(bar, "cine-fullscreen")
            verify(more !== null && more.visible)
            verify(fullBtn !== null && fullBtn.visible)
            const end = fullBtn.mapToItem(bar, fullBtn.width, fullBtn.height / 2)
            verify(end.x <= bar.width - 10, "Rightmost button ends at " + end.x + " in " + bar.width + "px bar")
            if (!data.capture) {
                const rail = findChild(bar, "cine-seek")
                verify(rail.width > bar.width * 0.65, "Full-island seek rail stays generous: " + rail.width + "/" + bar.width)
                compare(bar.implicitHeight, 64)
            } else {
                compare(bar.implicitHeight, 48)
            }
        }
        // Live capture: FG / multiplier / SR next to the preset pill, folding with width.
        function liveWidths() {
            const longPreset = "Long custom preset name ".repeat(8)
            const rows = []
            for (const full of [true, false])
                for (const controller of [false, true])
                    for (const ps5 of [false, true])
                        for (const four of [false, true])
                            for (let w = four ? 640 : 440; w <= (full ? 720 : 680); w += 20)
                                rows.push({tag: (full ? "full" : "min") + "-" + w + (controller ? "-pad" : "") + (ps5 ? "-ps5" : "") + (four ? "-4x" : ""),
                                           width: w, full: full, controller: controller, ps5: ps5, four: four, preset: longPreset})
            return rows
        }
        function test_live_controls_fit_data() { return liveWidths() }
        function test_live_controls_fit(data) {
            bar.width = data.width
            bar.fullscreen = data.full
            bar.controllerPanelAvailable = data.controller
            veyra.ps5 = {canEndStream: data.ps5, ending: false}
            veyra.hasSource = true
            veyra.isCapture = true
            veyra.currentPresetName = data.preset
            veyra.sourceName = "A capture device with a long product name ".repeat(3)
            if (data.four) veyra.fgMultiplierChoices = [2,3,4,6].map(m => ({id: String(m), label: m + "X"}))
            verify(waitForRendering(bar))
            waitForPolish(bar)
            const live = findChild(bar, "cine-live-enhance")
            const segments = findChild(bar, "cine-fg-segments")
            const chip = findChild(bar, "cine-fg-multiplier")
            const fullBtn = findChild(bar, "cine-fullscreen")
            verify(live && segments && chip && fullBtn)
            const room = (data.controller ? 36 : 0) + (data.ps5 ? 32 : 0)
            const segmentsFrom = 660 + room + (data.four ? 28 : 0)
            compare(live.visible, data.width >= 560 + room, "Live controls shown from " + (560 + room) + "px")
            compare(segments.visible, data.width >= segmentsFrom, "Multiplier segments from " + segmentsFrom + "px")
            if (live.visible) compare(chip.visible, !segments.visible, "One multiplier control at a time")
            const end = fullBtn.mapToItem(bar, fullBtn.width, fullBtn.height / 2)
            verify(end.x <= bar.width - 10, "Rightmost button ends at " + end.x + " in " + bar.width + "px bar")
            if (live.visible) {
                // Nothing on the left zone runs under the live group.
                const leftEdge = live.mapToItem(bar, 0, 0).x
                let leftEnd = 0
                for (const name of ["cine-play", "ps5-end-stream", "cine-volume", "cine-volume-value"]) {
                    const item = findChild(bar, name)
                    if (item && item.visible) leftEnd = Math.max(leftEnd, item.mapToItem(bar, item.width, 0).x)
                }
                verify(leftEnd <= leftEdge, "Left zone ends at " + leftEnd + ", live controls start at " + leftEdge)
                const title = findChild(bar, "cine-title")
                const titleEnd = title.mapToItem(bar, title.width, 0).x
                verify(titleEnd <= leftEdge, "Title ends at " + titleEnd + ", live controls start at " + leftEdge)
                // Without real fonts every glyph is an em-wide box and the widths mean nothing.
                if (Math.abs(narrowGlyphs.width - wideGlyphs.width) >= 1)
                    verify(title.width >= 30, "Title keeps " + title.width + "px")
                const pill = findChild(bar, "cine-preset")
                if (pill.visible) verify(live.mapToItem(bar, live.width, 0).x <= pill.mapToItem(bar, 0, 0).x + 0.5, "Live group before the preset pill")
            }
        }
        function test_live_controls_only_for_live_capture() {
            veyra.hasSource = true
            veyra.isCapture = false
            bar.width = 960
            verify(!findChild(bar, "cine-live-enhance").visible, "Files keep the bar as it was")
            veyra.isCapture = true
            bar.width = 720
            tryCompare(findChild(bar, "cine-live-enhance"), "visible", true)
        }
        function test_live_controls_use_hotkey_actions_without_focus() {
            bar.width = 720
            veyra.hasSource = true
            veyra.isCapture = true
            verify(waitForRendering(bar))
            waitForPolish(bar)
            const focusBefore = root.Window.window.activeFocusItem
            mouseClick(findChild(bar, "cine-fg"))
            mouseClick(findChild(bar, "cine-sr"))
            const x3 = findChild(bar, "cine-fg-x3")
            verify(x3 && x3.visible)
            mouseClick(x3)
            compare(veyra.calls, ["fg", "sr", "pick3"])
            compare(bar.interacting, false, "A tap does not hold the control window")
            compare(root.Window.window.activeFocusItem, focusBefore, "Taps take no keyboard focus")
            const count = veyra.seeks.length
            keyClick(Qt.Key_Right)
            tryVerify(function() { return veyra.seeks.length === count + 1 }, 500, "Shortcuts still fire after a tap")
            compare(moveSpy.count, 0)
        }
        function test_multiplier_with_fg_off_never_switches_it_on() {
            bar.width = 720
            veyra.hasSource = true
            veyra.isCapture = true
            veyra.fgEnabled = false
            verify(waitForRendering(bar))
            waitForPolish(bar)
            const x4 = findChild(bar, "cine-fg-x4")
            verify(x4 && x4.visible)
            mouseClick(x4)
            // pickFgMultiplier refuses with a notice while FG is off; the bar never
            // writes fgEnabled or fgMultiplier itself.
            compare(veyra.calls, ["pick4"])
            compare(veyra.fgEnabled, false)
            compare(veyra.fgMultiplier, 2)
        }
        function test_many_multipliers_fold_into_one_chip() {
            bar.width = 720
            veyra.hasSource = true
            veyra.isCapture = true
            veyra.fgMultiplierChoices = [2,3,4,5,6].map(m => ({id: String(m), label: m + "X"}))
            veyra.fgMultiplier = 5
            verify(waitForRendering(bar))
            waitForPolish(bar)
            verify(!findChild(bar, "cine-fg-segments").visible)
            const chip = findChild(bar, "cine-fg-multiplier")
            verify(chip.visible)
            compare(chip.text, "5X")
            mouseClick(chip)
            compare(veyra.calls, ["cycle"])
        }
        function test_scrub_data() {
            return [{tag:"fullscreen",full:true},{tag:"minimal",full:false}]
        }
        function test_scrub(data) {
            bar.fullscreen = data.full
            const rail = findChild(bar, "cine-seek")
            verify(rail !== null && rail.width > 500)
            const y = rail.height / 2
            mousePress(rail, rail.width * .2, y)
            verify(bar.interacting, "A pressed seek rail must keep the control window active")
            for (let i = 1; i <= 6; ++i) mouseMove(rail, rail.width * (.2 + .1*i), y, 30)
            mouseRelease(rail, rail.width * .8, y)
            compare(bar.interacting, false)
            verify(veyra.seeks.length > 0)
            fuzzyCompare(veyra.seeks[veyra.seeks.length-1], 80, 1)
            compare(moveSpy.count, 0, "Scrubbing must never move the window")
        }
        function test_drag_outside_clamps_and_retains_preview() {
            verify(waitForRendering(bar))
            const rail = findChild(bar, "cine-seek")
            tryVerify(function() { return rail.visible && rail.width > 500 && rail.height > 10 }, 500)
            const y = rail.height / 2
            mousePress(rail, rail.width * .5, y)
            mouseMove(rail, rail.width + 25, -25, 20)
            verify(bar.interacting)
            verify(bar.seekPreviewOpen, "Keep the preview inside the native mask while dragging outside")
            mouseRelease(rail, rail.width + 25, -25)
            compare(bar.interacting, false)
            compare(veyra.seeks[veyra.seeks.length-1], 100)
        }
        function test_capture_does_not_seek() {
            veyra.isCapture = true
            compare(bar.hasTimeline, false)
            compare(bar.implicitHeight, 48)
            compare(bar.interacting, false)
            compare(veyra.seeks.length, 0)
        }
        function test_click_seek() {
            const rail = findChild(bar, "cine-seek")
            mouseClick(rail, rail.width * .6, rail.height / 2)
            fuzzyCompare(veyra.seeks[veyra.seeks.length-1], 60, 1)
            compare(bar.interacting, false)
        }
        function test_live_seek_and_return_data() {
            return [{tag:"minimal",full:false},{tag:"fullscreen",full:true}]
        }
        function test_live_seek_and_return(data) {
            veyra.duration = 0
            veyra.liveTimeshift = {enabled: true, available: true, start: 10, end: 70}
            bar.fullscreen = data.full
            const rail = findChild(bar, "cine-seek")
            mouseClick(rail, rail.width * .5, rail.height / 2)
            fuzzyCompare(veyra.seeks[0], 40, 0.5)
            const live = findChild(bar, "cine-return-live")
            verify(live && live.visible)
            mouseClick(live)
            compare(veyra.seeks[1], 70)
        }
        function test_cancel_stops_pending_seek() {
            const rail = findChild(bar, "cine-seek")
            const y = rail.height / 2
            mousePress(rail, rail.width * .2, y)
            mouseMove(rail, rail.width * .7, y, 10)
            veyra.isCapture = true
            tryCompare(bar, "interacting", false)
            const count = veyra.seeks.length
            wait(180)
            compare(veyra.seeks.length, count)
            mouseRelease(rail, rail.width * .7, y)
        }
    }
}
