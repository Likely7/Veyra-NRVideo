// 自动配置 (专业模式): runs a short list of frame-generation setups on the playing source,
// measures each (output fps, 1% low, expired generated frames, skipped / stepped-down pairs,
// dropped source frames, GPU load) and lists the results with load labels. The user's own
// settings are saved first as a preset and put back when the run ends, is stopped or the
// dialog closes; a result is applied only on 应用.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "EffectSupport.js" as Support

DialogLayer {
    id: dlg
    objectName: "autotune-dialog"
    key: "autotune"
    glyph: "sparkles"
    title: qsTr("自动配置")
    sub: qsTr("实际跑几套补帧方案，按帧率、1% low、过期帧和显卡占用给出结果")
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
    readonly property string nrBlockedReason: Support.reason(veyra, "nr-enhance") || qsTr("当前显卡或运行包不支持 NR 画面增强")
    readonly property bool srAvailable: Support.available(veyra, "super-resolution")
    readonly property string srBlockedReason: Support.reason(veyra, "super-resolution") || qsTr("当前显卡或运行包不支持 AI 超分辨率")
    readonly property bool sourceReady: veyra.running && veyra.hasSource && veyra.sourceKind !== "image"
    readonly property bool liveSource: ["capture", "screen", "ps5", "xbox", "moonlight", "url", "stream"].indexOf(veyra.sourceKind) >= 0
    readonly property bool hdrBlocked: !capOk("hdr") || veyra.displayHdr <= 0
    readonly property string hdrBlockedReason: veyra.displayHdr <= 0 ? qsTr("Windows 没有为这台显示器开启 HDR，无法使用 RTX 视频 HDR")
                                                                     : (capReason("hdr") || qsTr("当前不可用"))

    actions: phase === "setup" ? [{ label: qsTr("取消") }, { label: qsTr("开始测试"), primary: true, icon: "play", enabled: sourceReady && anyFg }]
           : phase === "running" ? [{ label: qsTr("跳过这一套") }, { label: qsTr("停止测试") }]
           : [{ label: qsTr("恢复原设置") }, { label: qsTr("关闭"), primary: true }]
    onActionTriggered: label => {
        if (label === qsTr("开始测试")) start()
        else if (label === qsTr("跳过这一套")) finishStep(true)
        else if (label === qsTr("停止测试")) stop(qsTr("测试已停止，已恢复原设置"))
        else if (label === qsTr("恢复原设置")) { restore(); dialogHost.close() }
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
            add("vfg", 2, 2, qsTr("VFG 高 · 2X"))
            add("vfg", 2, 3, qsTr("VFG 高 · 3X"))
            add("vfg", 2, 4, qsTr("VFG 高 · 4X"))
            add("vfg", 1, 2, qsTr("VFG 中 · 2X"))
            add("vfg", 1, 3, qsTr("VFG 中 · 3X"))
            add("vfg", 1, 4, qsTr("VFG 中 · 4X"))
        } else {
            add("vfg", 2, 2, qsTr("VFG 高 · 2X"))
            if (avoidCudaMedium) {
                add("vfg", 4, 3, qsTr("VFG 混合（高+低）· 3X"))
                add("vfg", 4, 4, qsTr("VFG 混合（高+低）· 4X"))
                if (dmlMediumSafe) {
                    add("vfg", 1, 2, qsTr("VFG 中 · 2X"))
                    add("vfg", 1, 4, qsTr("VFG 中 · 4X"))
                } else {
                    add("vfg", 0, 2, qsTr("VFG 低 · 2X"))
                    add("vfg", 0, 4, qsTr("VFG 低 · 4X"))
                }
            } else {
                add("vfg", 3, 3, qsTr("VFG 混合（高+中）· 3X"))
                add("vfg", 3, 4, qsTr("VFG 混合（高+中）· 4X"))
                add("vfg", 1, 2, qsTr("VFG 中 · 2X"))
                add("vfg", 1, 4, qsTr("VFG 中 · 4X"))
            }
        }
        add("xess", -1, 2, qsTr("XeSS 补帧 · 2X"))
        if (!capOk("vfg")) add("dlss", -1, 2, qsTr("DLSS 帧生成 · 2X"))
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
        if (list.length === 0) { runNote = qsTr("这台电脑没有可用的补帧方式"); return }
        backupName = qsTr("自动配置前的设置") + " " + Qt.formatDateTime(new Date(), "MMdd-hhmmss")
        if (!veyra.savePresetAs(backupName, 31, veyra.nodeMode === 1)) { runNote = qsTr("无法先保存当前设置，测试没有开始"); backupName = ""; return }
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
        // Labels: load from the measured GPU, and one 推荐 / 最高帧率 / 最省电 each.
        const all = results.slice()
        for (const r of all) {
            r.load = !r.pass ? 3 : r.gpu < 0 ? 1 : r.gpu < 55 ? 0 : r.gpu < 80 ? 1 : r.gpu < 92 ? 2 : 3
            r.badges = []
        }
        const passing = all.filter(r => r.pass)
        const rec = passing.find(r => r.load <= 1) || passing.find(r => r.load <= 2) || passing[0]
        if (rec) rec.badges.push(qsTr("推荐"))
        if (passing.length > 1) {
            const fastest = passing.reduce((a, b) => b.fps > a.fps ? b : a)
            if (fastest !== rec) fastest.badges.push(qsTr("最高帧率"))
            const lightest = passing.reduce((a, b) => (b.gpu >= 0 && b.gpu < a.gpu) ? b : a)
            if (lightest !== rec && lightest !== fastest) lightest.badges.push(qsTr("最省显卡"))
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
        runNote = qsTr("已应用：%1").arg(r.name)
    }
    function saveResult(r) {
        applyResult(r)
        const name = qsTr("自动配置 · %1").arg(r.name)
        if (veyra.savePresetAs(name, 31, veyra.nodeMode === 1)) runNote = qsTr("已保存为预设：%1").arg(name)
        else runNote = qsTr("保存失败：名称可能已存在")
    }

    Timer {
        interval: 500; repeat: true
        running: dlg.phase === "running"
        onTriggered: {
            if (!dlg.sourceReady) { dlg.stop(qsTr("画面停止了，测试已中止并恢复原设置")); return }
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
            text: qsTr("请先连接采集卡或打开游戏画面/视频，再开始自动配置")
        }
        DialogNote {
            visible: dlg.sourceReady && !dlg.anyFg
            text: qsTr("这台电脑没有可用的补帧方式")
        }
        DialogSection { text: qsTr("游戏本身的帧率") }
        VSeg {
            objectName: "autotune-game"
            enabled: dlg.liveSource
            opacity: enabled ? 1 : 0.5
            options: [{id: "2", label: qsTr("稳定 30 帧")}, {id: "3", label: qsTr("30 帧但会掉帧")},
                      {id: "1", label: qsTr("60 帧")}, {id: "0", label: qsTr("不确定")}]
            current: String(dlg.game)
            onPicked: id => dlg.game = Number(id)
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: dlg.liveSource ? qsTr("决定去除重复帧的方式：稳定 30 帧用固定 60→30，会掉帧用智能兼容，60 帧关闭，不确定用自动识别")
                                 : qsTr("视频文件按片源帧率补帧，不需要去除重复帧")
            color: Theme.t2
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
        DialogSection { text: qsTr("想要的画质效果") }
        DialogGroup {
            VRow {
                label: qsTr("NR 画面增强")
                hint: dlg.nrAvailable ? qsTr("用你现在的 NR 层设置一起测") : dlg.nrBlockedReason
                VSwitch { objectName: "autotune-nr"; checked: dlg.wantNr && dlg.nrAvailable; enabled: dlg.nrAvailable; onToggled: on => dlg.wantNr = on }
            }
            VRow {
                label: qsTr("RTX 视频 HDR")
                hint: dlg.hdrBlocked ? dlg.hdrBlockedReason : qsTr("把 SDR 画面转成 HDR")
                VSwitch { objectName: "autotune-video-hdr"; checked: dlg.wantVideoHdr && !dlg.hdrBlocked; enabled: !dlg.hdrBlocked; onToggled: on => dlg.wantVideoHdr = on }
            }
            VRow {
                label: qsTr("AI 超分辨率")
                hint: dlg.srAvailable ? qsTr("用你现在的超分设置一起测") : dlg.srBlockedReason
                VSwitch { objectName: "autotune-sr"; checked: dlg.wantSr && dlg.srAvailable; enabled: dlg.srAvailable; onToggled: on => dlg.wantSr = on }
            }
            VRow {
                label: qsTr("抗锯齿")
                hint: qsTr("PS5 / Xbox 主机游戏不建议开：主机自带抗锯齿，叠加会发糊，还多占显卡")
                VSwitch { objectName: "autotune-aa"; checked: dlg.wantAa; onToggled: on => dlg.wantAa = on }
            }
        }
        DialogSection { text: qsTr("测试时长") }
        VSeg {
            objectName: "autotune-length"
            options: [{id: "0", label: qsTr("快速（每套 8 秒）")}, {id: "1", label: qsTr("标准（每套 15 秒）")}, {id: "2", label: qsTr("深度（每套 30 秒）")}]
            current: String(dlg.lengthIndex)
            onPicked: id => dlg.lengthIndex = Number(id)
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("将测试 %1 套方案，约 %2 分钟。测试时请保持游戏在动（不要停在菜单），结束后自动恢复你原来的设置。")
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
                  ? qsTr("正在测试第 %1 / %2 套：%3").arg(dlg.current + 1).arg(dlg.candidates.length).arg(dlg.candidates[dlg.current].name) : ""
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
            text: dlg.sampleStarted > 0 ? qsTr("实时：%1 fps · 1% low %2 · 显卡 %3%").arg(veyra.submitFps.toFixed(1))
                                              .arg(veyra.submitLowFps > 0 ? veyra.submitLowFps.toFixed(1) : "—").arg(Math.round(veyra.gpuUtilization))
                                       : qsTr("切换中，等画面稳定…")
            color: Theme.t2
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("请保持游戏画面在动。“跳过这一套”只跳过当前方案；“停止测试”会恢复原设置。")
            color: Theme.t3
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
    }

    // ---- results ---------------------------------------------------------
    ColumnLayout {
        visible: dlg.phase === "done" || (dlg.phase === "running" && dlg.results.length > 0)
        Layout.fillWidth: true
        spacing: 6
        DialogSection { text: dlg.phase === "done" ? qsTr("测试结果（已恢复原设置，点“应用”使用某一套）") : qsTr("已完成") }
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
                border.color: (modelData.badges || []).indexOf(qsTr("推荐")) >= 0 ? Theme.accent : Theme.stroke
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
                            text: row.modelData.load === 0 ? qsTr("低负载") : row.modelData.load === 1 ? qsTr("中负载")
                                  : row.modelData.load === 2 ? qsTr("高负载") : qsTr("超载（不推荐）")
                            kind: row.modelData.load === 3 ? "warn" : row.modelData.load === 0 ? "ok" : ""
                        }
                        Repeater {
                            model: row.modelData.badges || []
                            VTag { required property var modelData; text: modelData; kind: "acc" }
                        }
                        Item { Layout.fillWidth: true }
                        VButton {
                            visible: dlg.phase === "done" && !row.modelData.userSkipped
                            text: qsTr("应用")
                            primary: (row.modelData.badges || []).indexOf(qsTr("推荐")) >= 0
                            onClicked: dlg.applyResult(row.modelData)
                        }
                        VButton {
                            visible: dlg.phase === "done" && !row.modelData.userSkipped
                            ghost: true
                            text: qsTr("存为预设")
                            onClicked: dlg.saveResult(row.modelData)
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        visible: row.modelData.fps !== undefined
                        text: qsTr("平均 %1 fps（目标 %2）· 1% low %3 · 显卡 %4%")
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
                        text: qsTr("过期帧 %1（%2%）· 降档/跳过 %3 · 丢弃源帧 %4%")
                              .arg(row.modelData.expired || 0).arg((row.modelData.expiredPct || 0).toFixed(1))
                              .arg(row.modelData.fgSkips || 0).arg((row.modelData.droppedPct || 0).toFixed(1))
                        color: Theme.t2
                        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        visible: row.modelData.overload === true || row.modelData.userSkipped === true || row.modelData.fps === undefined
                        text: row.modelData.overload ? qsTr("持续降档：这台电脑跑不满这一套，已提前结束")
                              : row.modelData.userSkipped === true ? qsTr("已跳过") : qsTr("没有测到数据")
                        color: Theme.warn
                        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                    }
                }
            }
        }
    }
}
