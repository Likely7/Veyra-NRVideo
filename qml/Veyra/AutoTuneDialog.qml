// Autoconfiguration (Professional mode): runs a short list of frame-generation setups on the playing source,
// measures each (output fps, 1% low, expired generated frames, skipped / stepped-down pairs,
// dropped source frames, GPU load) and lists the results with load labels. The user's own
// settings are saved first as a preset and put back when the run ends, is stopped or the
// dialog closes; a result is applied only on application.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "EffectSupport.js" as Support

DialogLayer {
    id: dlg
    objectName: "autotune-dialog"
    key: "autotune"
    glyph: "sparkles"
    title: qsTr("Auto setup")
    sub: qsTr("Runs a few frame-generation setups for real and reports frame rate, 1% low, expired frames and GPU load")
    dialogWidth: 660

    // ---- state ---------------------------------------------------------
    property string phase: "setup"          // setup | running | done
    property int game: 2                     // 0 unknown, 1 stable 60, 2 stable 30, 3 30 that drops
    property bool wantNr: veyra.nrEnabled
    property bool wantSr: veyra.srEnabled
    property bool wantVideoHdr: veyra.videoHdr && !hdrBlocked
    property bool wantAa: false
    property int lengthIndex: 1             // 0 quick 8 s, 1 standard 15 s, 2 deep 30 s
    readonly property var lengths: [8, 15, 30]
    property var candidates: []
    property var results: []
    property int current: -1
    property string backupName: ""
    property string runNote: ""
    // live sampling of the candidate under test
    property double stepStarted: 0
    property double sampleStarted: 0
    property var firstSample: null
    property var lastSample: null
    // Counters summed from sample to sample: a seek, a loop or a settings reset zeroes the
    // engine's counters, which a first/last difference would turn into negative rates.
    property var sums: ({})
    readonly property var counterKeys: ["realPresented", "generatedPresented", "expired", "skipped", "reduced",
                                         "sourceAccepted", "mailboxOverwritten", "xessPresented"]
    property int stepDownTicks: 0
    property double gpuSum: 0
    property int gpuCount: 0
    property double fpsMin: 0
    property bool aborting: false

    readonly property var caps: veyra.effectCapabilities || ({})
    function capOk(id) { return !!(caps[id] && caps[id].available) }
    function capReason(id) { return caps[id] && caps[id].reason ? caps[id].reason : "" }
    readonly property bool nrAvailable: Support.available(veyra, "nr-enhance")
    readonly property string nrBlockedReason: Support.reason(veyra, "nr-enhance") || qsTr("NR Enhancement is not supported by this GPU or package")
    readonly property bool srAvailable: Support.available(veyra, "super-resolution")
    readonly property string srBlockedReason: Support.reason(veyra, "super-resolution") || qsTr("AI Super Resolution is not supported by this GPU or package")
    readonly property bool sourceReady: veyra.running && veyra.hasSource && veyra.sourceKind !== "image"
    readonly property bool liveSource: ["capture", "screen", "ps5", "xbox", "moonlight", "url", "stream"].indexOf(veyra.sourceKind) >= 0
    readonly property bool hdrBlocked: !capOk("hdr") || veyra.displayHdr <= 0
    readonly property string hdrBlockedReason: veyra.displayHdr <= 0 ? qsTr("Windows HDR is off for this monitor, so RTX Video HDR cannot be used")
                                                                     : (capReason("hdr") || qsTr("Unavailable now"))

    actions: phase === "setup" ? [{ label: qsTr("Cancel") }, { label: qsTr("Start test"), primary: true, icon: "play", enabled: sourceReady && anyFg }]
           : phase === "running" ? [{ label: qsTr("Skip this one") }, { label: qsTr("Stop test") }]
           : [{ label: qsTr("Restore original") }, { label: qsTr("Close"), primary: true }]
    onActionTriggered: label => {
        if (label === qsTr("Start test")) start()
        else if (label === qsTr("Skip this one")) finishStep(true)
        else if (label === qsTr("Stop test")) stop(qsTr("Test stopped; your settings were restored"))
        else if (label === qsTr("Restore original")) { restore(); dialogHost.close() }
        else dialogHost.close()
    }
    onOpened: {
        phase = "setup"
        results = []
        runNote = ""
        wantNr = veyra.nrEnabled
        wantSr = veyra.srEnabled
        wantVideoHdr = veyra.videoHdr && !hdrBlocked
    }
    onShownChanged: {
        if (!shown && phase === "running") stop("")
    }

    // ---- candidates (strongest frame generation first) -------------------
    readonly property bool anyFg: capOk("vfg") || capOk("dlss") || capOk("xess") || capOk("fsr4") || capOk("fsr3") || capOk("amdfrc")
    function contentFpsGuess() {
        const fps = veyra.sourceFps > 0 ? veyra.sourceFps : 60
        if (liveSource && fps > 47 && fps < 62 && (game === 2 || game === 3)) return fps / 2
        return fps
    }
    function buildCandidates() {
        const refresh = veyra.displayRefreshHz > 1 ? veyra.displayRefreshHz : 60
        const content = contentFpsGuess()
        const maxMult = Math.max(2, Math.min(4, Math.floor(refresh / Math.max(1, content) + 0.05)))
        const list = []
        const add = (backend, quality, mult, name) => { if (mult <= maxMult && capOk(backend)) list.push({ backend: backend, quality: quality, mult: mult, name: name }) }
        const dmlMediumSafe = !!(veyra.vfgPerfOptimized && veyra.vfgPerfOptimizedAvailable)
        const avoidCudaMedium = !!(veyra.isAdaGpu || veyra.vfgAdaMediumLocked)
        if (veyra.vfgPerfOptimizedLocked) {
            add("vfg", 2, 2, qsTr("VFG High · 2X"))
            add("vfg", 2, 3, qsTr("VFG High · 3X"))
            add("vfg", 2, 4, qsTr("VFG High · 4X"))
            add("vfg", 1, 2, qsTr("VFG Medium · 2X"))
            add("vfg", 1, 3, qsTr("VFG Medium · 3X"))
            add("vfg", 1, 4, qsTr("VFG Medium · 4X"))
        } else {
            add("vfg", 2, 2, qsTr("VFG High · 2X"))
            if (avoidCudaMedium) {
                add("vfg", 4, 3, qsTr("VFG Mixed (High+Low) · 3X"))
                add("vfg", 4, 4, qsTr("VFG Mixed (High+Low) · 4X"))
                if (dmlMediumSafe) {
                    add("vfg", 1, 2, qsTr("VFG Medium · 2X"))
                    add("vfg", 1, 4, qsTr("VFG Medium · 4X"))
                } else {
                    add("vfg", 0, 2, qsTr("VFG Low · 2X"))
                    add("vfg", 0, 4, qsTr("VFG Low · 4X"))
                }
            } else {
                add("vfg", 3, 3, qsTr("VFG Mixed (High+Medium) · 3X"))
                add("vfg", 3, 4, qsTr("VFG Mixed (High+Medium) · 4X"))
                add("vfg", 1, 2, qsTr("VFG Medium · 2X"))
                add("vfg", 1, 4, qsTr("VFG Medium · 4X"))
            }
        }
        add("xess", -1, 2, qsTr("XeSS frame generation · 2X"))
        if (!capOk("vfg")) add("dlss", -1, 2, qsTr("DLSS Frame Generation · 2X"))
        add("fsr4", -1, 2, qsTr("FSR 4 ML · 2X"))
        if (!capOk("fsr4")) add("fsr3", -1, 2, qsTr("FSR 3.1 · 2X"))
        if (!capOk("vfg") && !capOk("xess")) add("amdfrc", -1, 2, qsTr("AMD FRC · 2X"))
        return list.slice(0, 6)
    }
    function contentRateForGame() {
        const fps = veyra.sourceFps
        if (!liveSource || !(fps > 47 && fps < 62)) return veyra.contentRate
        return game === 1 ? 0 : game === 2 ? 6 : game === 3 ? 5 : 1
    }

    // ---- run -------------------------------------------------------------
    function start() {
        if (!sourceReady) return
        const list = buildCandidates()
        if (list.length === 0) { runNote = qsTr("No frame generation method is available on this PC"); return }
        backupName = qsTr("Settings before auto setup") + " " + Qt.formatDateTime(new Date(), "MMdd-hhmmss")
        if (!veyra.savePresetAs(backupName, 31, veyra.nodeMode === 1)) { runNote = qsTr("Could not save your current settings first, so the test did not start"); backupName = ""; return }
        candidates = list
        results = []
        runNote = ""
        veyra.contentRate = contentRateForGame()
        veyra.nrEnabled = wantNr && nrAvailable
        veyra.srEnabled = wantSr && srAvailable
        veyra.videoHdr = wantVideoHdr && !hdrBlocked
        veyra.antiAliasEnabled = wantAa
        veyra.vfgAutoRegulate = false
        phase = "running"
        current = -1
        nextStep()
    }
    function applyCandidate(c) {
        veyra.fgBackendName = c.backend
        if (c.backend === "vfg" && c.quality >= 0) veyra.vfgQuality = c.quality
        veyra.fgMultiplier = c.mult
        veyra.fgEnabled = true
    }
    function nextStep() {
        current += 1
        if (current >= candidates.length) { finishRun(); return }
        applyCandidate(candidates[current])
        stepStarted = Date.now(); sampleStarted = 0
        firstSample = null; lastSample = null; sums = ({})
        stepDownTicks = 0; gpuSum = 0; gpuCount = 0; fpsMin = 1e9
        aborting = false
    }
    function finishStep(skipped) {
        if (phase !== "running" || current < 0 || current >= candidates.length) return
        const c = candidates[current]
        const r = { name: c.name, backend: c.backend, quality: c.quality, mult: c.mult, userSkipped: !!skipped, overload: aborting }
        if (firstSample && lastSample) {
            const dt = Math.max(0.5, (Date.now() - sampleStarted) / 1000)
            const d = k => Number(sums[k] || 0)
            // XeSS presents its generated frames itself (display side): count the SDK's
            // presents, and its 1% low is not measurable from Veyra's own Present calls.
            const xess = c.backend === "xess" && d("xessPresented") > 0
            const presented = Math.max(d("realPresented") + d("generatedPresented"), d("xessPresented"))
            const expired = d("expired")
            r.fps = presented / dt
            r.low1 = xess ? -1 : Number(lastSample.low1)
            r.gpu = gpuCount ? gpuSum / gpuCount : -1
            r.expired = expired
            r.expiredPct = (d("generatedPresented") + expired) > 0 ? 100 * expired / (d("generatedPresented") + expired) : 0
            r.fgSkips = d("skipped") + d("reduced")
            r.dropped = d("mailboxOverwritten")
            r.droppedPct = (d("sourceAccepted") + d("mailboxOverwritten")) > 0 ? 100 * d("mailboxOverwritten") / (d("sourceAccepted") + d("mailboxOverwritten")) : 0
            r.stepDownSec = stepDownTicks / 2
            r.target = contentFpsGuess() * c.mult
            r.steadiness = r.fps > 0 && r.low1 > 0 ? Math.min(1, r.low1 / r.fps) : 0
            r.pass = !r.overload && r.stepDownSec < 1 && r.expiredPct < 2 && r.fps >= r.target * 0.9
        } else {
            r.pass = false
        }
        const all = results.slice()
        all.push(r)
        results = all
        nextStep()
    }
    function finishRun() {
        restore()
        // Labels: load from the measured GPU, and one recommended / highest frame rate / most power efficient each.
        const all = results.slice()
        for (const r of all) {
            r.load = !r.pass ? 3 : r.gpu < 0 ? 1 : r.gpu < 55 ? 0 : r.gpu < 80 ? 1 : r.gpu < 92 ? 2 : 3
            r.badges = []
        }
        const passing = all.filter(r => r.pass)
        const rec = passing.find(r => r.load <= 1) || passing.find(r => r.load <= 2) || passing[0]
        if (rec) rec.badges.push(qsTr("Recommended"))
        if (passing.length > 1) {
            const fastest = passing.reduce((a, b) => b.fps > a.fps ? b : a)
            if (fastest !== rec) fastest.badges.push(qsTr("Highest frame rate"))
            const lightest = passing.reduce((a, b) => (b.gpu >= 0 && b.gpu < a.gpu) ? b : a)
            if (lightest !== rec && lightest !== fastest) lightest.badges.push(qsTr("Lightest on GPU"))
        }
        results = all
        phase = "done"
        current = -1
    }
    function restore() {
        if (!backupName) return
        const p = veyra.presets.find(x => x.name === backupName)
        if (p) { veyra.applyPresetIndex(p.index); veyra.deletePreset(p.index) }
        backupName = ""
    }
    function stop(note) {
        restore()
        phase = "setup"
        current = -1
        runNote = note
    }
    function applyResult(r) {
        veyra.contentRate = contentRateForGame()
        veyra.nrEnabled = wantNr && nrAvailable
        veyra.srEnabled = wantSr && srAvailable
        veyra.videoHdr = wantVideoHdr && !hdrBlocked
        veyra.antiAliasEnabled = wantAa
        veyra.vfgAutoRegulate = false
        applyCandidate(r)
        runNote = qsTr("Applied: %1").arg(r.name)
    }
    function saveResult(r) {
        applyResult(r)
        const name = qsTr("Auto setup · %1").arg(r.name)
        if (veyra.savePresetAs(name, 31, veyra.nodeMode === 1)) runNote = qsTr("Saved as preset: %1").arg(name)
        else runNote = qsTr("Save failed: the name may already exist")
    }

    Timer {
        interval: 500; repeat: true
        running: dlg.phase === "running"
        onTriggered: {
            if (!dlg.sourceReady) { dlg.stop(qsTr("The picture stopped; the test was cancelled and your settings restored")); return }
            const now = Date.now()
            const settle = 3500
            if (now - dlg.stepStarted < settle || veyra.applying) return
            const s = veyra.autoTuneSample()
            if (!dlg.firstSample) { dlg.firstSample = s; dlg.lastSample = s; dlg.sampleStarted = now; return }
            const sums = Object.assign({}, dlg.sums)
            for (const k of dlg.counterKeys) {
                const cur = Number(s[k]), prev = Number(dlg.lastSample[k])
                sums[k] = (sums[k] || 0) + (cur >= prev ? cur - prev : cur)
            }
            dlg.sums = sums
            dlg.lastSample = s
            if (s.gpu >= 0) { dlg.gpuSum += s.gpu; dlg.gpuCount += 1 }
            dlg.fpsMin = Math.min(dlg.fpsMin, s.submitFps)
            if (s.stepDown) dlg.stepDownTicks += 1
            // Early stop: stepped down for 3 s - this setup cannot hold its multiplier here.
            if (dlg.stepDownTicks >= 6) { dlg.aborting = true; dlg.finishStep(false); return }
            if (now - dlg.sampleStarted >= dlg.lengths[dlg.lengthIndex] * 1000) dlg.finishStep(false)
        }
    }

    // ---- setup -----------------------------------------------------------
    ColumnLayout {
        visible: dlg.phase === "setup"
        Layout.fillWidth: true
        spacing: 8
        DialogNote {
            visible: !dlg.sourceReady
            text: qsTr("Connect a capture card or open a game / video first, then start auto setup")
        }
        DialogNote {
            visible: dlg.sourceReady && !dlg.anyFg
            text: qsTr("No frame generation method is available on this PC")
        }
        DialogSection { text: qsTr("The game’s own frame rate") }
        VSeg {
            objectName: "autotune-game"
            enabled: dlg.liveSource
            opacity: enabled ? 1 : 0.5
            options: [{id: "2", label: qsTr("Steady 30 fps")}, {id: "3", label: qsTr("30 fps with drops")},
                      {id: "1", label: qsTr("60 fps")}, {id: "0", label: qsTr("Not sure")}]
            current: String(dlg.game)
            onPicked: id => dlg.game = Number(id)
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: dlg.liveSource ? qsTr("This sets duplicate-frame removal: steady 30 fps uses fixed 60→30, 30 with drops uses smart compatible, 60 fps turns it off, not sure uses automatic detection")
                                 : qsTr("Video files are interpolated at their own frame rate; no duplicate removal needed")
            color: Theme.t2
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
        DialogSection { text: qsTr("Picture effects you want") }
        DialogGroup {
            VRow {
                label: qsTr("NR enhancement")
                hint: dlg.nrAvailable ? qsTr("Tested with your current NR layers") : dlg.nrBlockedReason
                VSwitch { objectName: "autotune-nr"; checked: dlg.wantNr && dlg.nrAvailable; enabled: dlg.nrAvailable; onToggled: on => dlg.wantNr = on }
            }
            VRow {
                label: qsTr("RTX Video HDR")
                hint: dlg.hdrBlocked ? dlg.hdrBlockedReason : qsTr("Turns an SDR picture into HDR")
                VSwitch { objectName: "autotune-video-hdr"; checked: dlg.wantVideoHdr && !dlg.hdrBlocked; enabled: !dlg.hdrBlocked; onToggled: on => dlg.wantVideoHdr = on }
            }
            VRow {
                label: qsTr("AI Super Resolution")
                hint: dlg.srAvailable ? qsTr("Tested with your current super resolution settings") : dlg.srBlockedReason
                VSwitch { objectName: "autotune-sr"; checked: dlg.wantSr && dlg.srAvailable; enabled: dlg.srAvailable; onToggled: on => dlg.wantSr = on }
            }
            VRow {
                label: qsTr("Anti-aliasing")
                hint: qsTr("Not recommended for PS5 / Xbox games: consoles already apply anti-aliasing, adding more blurs the picture and costs GPU time")
                VSwitch { objectName: "autotune-aa"; checked: dlg.wantAa; onToggled: on => dlg.wantAa = on }
            }
        }
        DialogSection { text: qsTr("Test length") }
        VSeg {
            objectName: "autotune-length"
            options: [{id: "0", label: qsTr("Quick (8 s each)")}, {id: "1", label: qsTr("Standard (15 s each)")}, {id: "2", label: qsTr("Thorough (30 s each)")}]
            current: String(dlg.lengthIndex)
            onPicked: id => dlg.lengthIndex = Number(id)
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Will test %1 setups, about %2 min. Keep the game moving during the test (not on a menu); your own settings come back automatically at the end.")
                  .arg(dlg.buildCandidates().length).arg(Math.max(1, Math.round(dlg.buildCandidates().length * (dlg.lengths[dlg.lengthIndex] + 4) / 60)))
            color: Theme.t2
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
        DialogNote { visible: dlg.runNote.length > 0; text: dlg.runNote }
    }

    // ---- running ---------------------------------------------------------
    ColumnLayout {
        visible: dlg.phase === "running"
        Layout.fillWidth: true
        spacing: 8
        Text {
            Layout.fillWidth: true
            text: dlg.current >= 0 && dlg.current < dlg.candidates.length
                  ? qsTr("Testing %1 of %2: %3").arg(dlg.current + 1).arg(dlg.candidates.length).arg(dlg.candidates[dlg.current].name) : ""
            color: Theme.t1
            font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 6; radius: 3
            color: Theme.card3
            Rectangle {
                height: parent.height; radius: 3
                color: Theme.accent
                width: parent.width * Math.min(1, (dlg.current + (dlg.sampleStarted > 0 ? Math.min(1, (progressClock.now - dlg.sampleStarted) / (dlg.lengths[dlg.lengthIndex] * 1000)) : 0)) / Math.max(1, dlg.candidates.length))
            }
        }
        Timer { id: progressClock; property double now: Date.now(); interval: 250; repeat: true; running: dlg.phase === "running"; onTriggered: now = Date.now() }
        Text {
            Layout.fillWidth: true
            text: dlg.sampleStarted > 0 ? qsTr("Live: %1 fps · 1% low %2 · GPU %3%").arg(veyra.submitFps.toFixed(1))
                                              .arg(veyra.submitLowFps > 0 ? veyra.submitLowFps.toFixed(1) : "—").arg(Math.round(veyra.gpuUtilization))
                                       : qsTr("Switching, waiting for the picture to settle…")
            color: Theme.t2
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Keep the game moving. “Skip this one” skips only the current setup; “Stop test” restores your settings.")
            color: Theme.t3
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
    }

    // ---- results ---------------------------------------------------------
    ColumnLayout {
        visible: dlg.phase === "done" || (dlg.phase === "running" && dlg.results.length > 0)
        Layout.fillWidth: true
        spacing: 6
        DialogSection { text: dlg.phase === "done" ? qsTr("Results (your settings are back; press “Apply” to use one)") : qsTr("Finished") }
        DialogNote { visible: dlg.phase === "done" && dlg.runNote.length > 0; text: dlg.runNote }
        Repeater {
            model: dlg.results
            Rectangle {
                id: row
                required property var modelData
                objectName: "autotune-result"
                Layout.fillWidth: true
                implicitHeight: rowBody.implicitHeight + 18
                radius: 10
                color: Theme.card3
                border.width: 1
                border.color: (modelData.badges || []).indexOf(qsTr("Recommended")) >= 0 ? Theme.accent : Theme.stroke
                ColumnLayout {
                    id: rowBody
                    anchors.fill: parent
                    anchors.margins: 9
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            text: row.modelData.name
                            color: Theme.t1
                            font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold
                        }
                        VTag {
                            visible: dlg.phase === "done"
                            text: row.modelData.load === 0 ? qsTr("Low load") : row.modelData.load === 1 ? qsTr("Medium load")
                                  : row.modelData.load === 2 ? qsTr("High load") : qsTr("Overloaded (not recommended)")
                            kind: row.modelData.load === 3 ? "warn" : row.modelData.load === 0 ? "ok" : ""
                        }
                        Repeater {
                            model: row.modelData.badges || []
                            VTag { required property var modelData; text: modelData; kind: "acc" }
                        }
                        Item { Layout.fillWidth: true }
                        VButton {
                            visible: dlg.phase === "done" && !row.modelData.userSkipped
                            text: qsTr("Apply")
                            primary: (row.modelData.badges || []).indexOf(qsTr("Recommended")) >= 0
                            onClicked: dlg.applyResult(row.modelData)
                        }
                        VButton {
                            visible: dlg.phase === "done" && !row.modelData.userSkipped
                            ghost: true
                            text: qsTr("Save as preset")
                            onClicked: dlg.saveResult(row.modelData)
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        visible: row.modelData.fps !== undefined
                        text: qsTr("Average %1 fps (target %2) · 1% low %3 · GPU %4%")
                              .arg((row.modelData.fps || 0).toFixed(1)).arg(Math.round(row.modelData.target || 0))
                              .arg(row.modelData.low1 > 0 ? row.modelData.low1.toFixed(1) : "—")
                              .arg(row.modelData.gpu >= 0 ? Math.round(row.modelData.gpu) : "—")
                        color: Theme.t1
                        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        visible: row.modelData.fps !== undefined
                        text: qsTr("Expired frames %1 (%2%) · stepped down / skipped %3 · dropped source frames %4%")
                              .arg(row.modelData.expired || 0).arg((row.modelData.expiredPct || 0).toFixed(1))
                              .arg(row.modelData.fgSkips || 0).arg((row.modelData.droppedPct || 0).toFixed(1))
                        color: Theme.t2
                        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        visible: row.modelData.overload === true || row.modelData.userSkipped === true || row.modelData.fps === undefined
                        text: row.modelData.overload ? qsTr("Kept stepping down: this PC cannot run this setup in full; ended early")
                              : row.modelData.userSkipped === true ? qsTr("Skipped") : qsTr("No data measured")
                        color: Theme.warn
                        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                    }
                }
            }
        }
    }
}
