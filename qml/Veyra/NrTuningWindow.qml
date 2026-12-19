// Standalone resizable Veyra NR Tuning Studio: native owned window with dark/dusk/light
// grading-console visual hierarchy, 100% full NR layer parameter coverage across 5 workspaces,
// upgraded 4-plane + Z-wheel 2D Texture Sculpt Pad, and Veyra-original Neural Engine Sculpting
// (12 high-impact controls + 5-Band Neural Depth EQ distilled from RTX 5070 empirical sweeps).
import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Layouts
import "EffectSupport.js" as Support
import "NrNeuralSchema.js" as Neural

Window {
    id: win
    objectName: "nrTuningWindow"
    required property Window owner
    property bool pinned: false
    property int savedWidth: 1060
    property int savedHeight: 740
    property int targetNodeIndex: -1
    property string activeSection: "core" // core | detail | guard | neural | pipeline
    signal pinnedToggled(bool on)
    signal sizeSaved(int w, int h)

    transientParent: owner
    flags: Qt.Tool | Qt.FramelessWindowHint | (pinned ? Qt.WindowStaysOnTopHint : 0)
    color: "transparent"
    width: Math.max(minimumWidth, Math.min(1800, savedWidth))
    height: Math.max(minimumHeight, Math.min(1400, savedHeight))
    minimumWidth: 760
    minimumHeight: 540

    property bool positioned: false
    function saveCurrentSize() {
        sizeSaved(Math.max(minimumWidth, Math.min(1800, Math.round(width))),
                  Math.max(minimumHeight, Math.min(1400, Math.round(height))))
    }
    Timer {
        id: sizeSaveTimer
        interval: 400
        onTriggered: if (win.visible) win.saveCurrentSize()
    }
    onVisibleChanged: {
        if (!visible && positioned) {
            sizeSaveTimer.stop()
            if (width !== savedWidth || height !== savedHeight) saveCurrentSize()
        }
    }
    onWidthChanged: if (positioned && visible) sizeSaveTimer.restart()
    onHeightChanged: if (positioned && visible) sizeSaveTimer.restart()

    readonly property var allLayers: veyra.nrLayers || []
    readonly property var activeLayer: {
        if (!allLayers || allLayers.length === 0) return null
        const hit = allLayers.find(l => l.index === targetNodeIndex)
        return hit || allLayers[0]
    }
    readonly property int activeLayerOrdinal: {
        if (!allLayers || !activeLayer) return 0
        for (let i = 0; i < allLayers.length; ++i)
            if (allLayers[i].index === activeLayer.index) return i + 1
        return 1
    }

    function openLayer(nodeIndex, tab) {
        if (nodeIndex >= 0) targetNodeIndex = nodeIndex
        else if (allLayers.length > 0 && targetNodeIndex < 0) targetNodeIndex = allLayers[0].index
        if (tab && tab.length > 0) {
            activeSection = (tab === "core" || tab === "detail" || tab === "guard" || tab === "neural" || tab === "pipeline")
                            ? tab : "core"
        }
        if (!positioned) {
            const s = owner.screen
            const right = s ? s.virtualX + s.width : owner.x + owner.width
            const bottom = s ? s.virtualY + s.height : owner.y + owner.height
            x = Math.max(s ? s.virtualX : 0, Math.min(owner.x + Math.round((owner.width - width) / 2), right - width))
            y = Math.max(s ? s.virtualY : 0, Math.min(owner.y + Math.round((owner.height - height) / 2), bottom - height))
            positioned = true
        }
        show(); raise(); requestActivate()
    }

    onClosing: event => { event.accepted = false; hide() }
    Connections {
        target: win.owner
        function onClosing(event) { win.hide() }
    }

    FocusScope {
        anchors.fill: parent
        focus: true
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Escape && win.visible) {
                win.hide()
                event.accepted = true
            }
        }

        // Lazy-load the studio UI only while visible (0 idle CPU/RAM when closed).
        Loader {
            id: studioLoader
            anchors.fill: parent
            active: win.visible
            sourceComponent: Rectangle {
                id: frame
                color: Theme.bgMid
                radius: Theme.rWindow
                border.width: 1
                border.color: Theme.stroke2
                clip: true

                readonly property var nrLayer: win.activeLayer
                readonly property bool hasLayer: !!nrLayer
                readonly property bool residualStack: !!nrLayer && (nrLayer.residualStack ?? false)
                readonly property bool amdNr: !!nrLayer && (nrLayer.runtime === 4)
                readonly property int labModel: nrLayer ? (nrLayer.labModel ?? 0) : 0
                readonly property bool runtimeAvailable: !!nrLayer && Support.available(veyra, "nr" + nrLayer.runtime)
                readonly property bool manualSize: !!nrLayer && (nrLayer.manualSize ?? false)
                property int lastManualPercent: 100
                property string autoReason: ""

                function updateAutoReason() {
                    if (!nrLayer) { autoReason = ""; return }
                    autoReason = veyra.nrAutoSelectionReason(nrLayer.index)
                    if (nrLayer.manualSize) lastManualPercent = nrLayer.sizePercent ?? 100
                }

                readonly property string amdRuntimeLabel: {
                    const choices = veyra.nrRuntimeChoices || []
                    const choice = choices.find(entry => String(entry.id) === "4")
                    return choice ? choice.label : qsTr("RX 7000 / 9000 · AMD NR（实验）")
                }

                readonly property var sizeChoices: [
                    {id:"2",label:"480p"}, {id:"3",label:"720p"}, {id:"4",label:"900p"},
                    {id:"0",label:qsTr("1080p · 默认")},
                    {id:"5",label:"1440p",disabled:amdNr,note:amdNr ? qsTr("AMD NR 最高 1080p 像素预算") : ""},
                    {id:"1",label:qsTr("原生"),disabled:amdNr,note:amdNr ? qsTr("AMD NR 最高 1080p 像素预算") : ""},
                    {id:"6",label:qsTr("自动（按负载）"),disabled:autoReason.length > 0,note:autoReason},
                    {id:"manual",label:qsTr("手动")}
                ]
                readonly property string sizeLabel: !hasLayer ? ""
                    : manualSize ? (qsTr("手动 · %1%").arg(nrLayer.sizePercent ?? 100))
                    : (sizeChoices.find(o => Number(o.id) === nrLayer.sizePolicy)?.label ?? qsTr("未知"))

                function usesWeb(key) {
                    const prefs = veyra.preferences
                    return (prefs[key] ?? (prefs.nrWebEditor === true ? "web" : "list")) === "web"
                }
                readonly property bool residualWeb: usesWeb("nrResidualView")
                readonly property bool correctionWeb: usesWeb("nrCorrectionView")

                readonly property var inferenceResidualSpecs: [
                    {key:"total",label:qsTr("总增强力度"),hint:qsTr("整体倍率（最高 5.00）；默认 1.00"),min:0,max:5,defaultValue:1},
                    {key:"darken",label:qsTr("暗部对比力度"),hint:qsTr("控制 AI 让暗处更深邃的程度"),min:0,max:3.5,defaultValue:1},
                    {key:"brighten",label:qsTr("亮部提亮力度"),hint:qsTr("控制 AI 提亮高光与细节的程度"),min:0,max:3.5,defaultValue:1},
                    {key:"color",label:qsTr("色彩增艳力度"),hint:qsTr("控制 AI 增加色彩饱和的程度"),min:0,max:3.5,defaultValue:1},
                    {key:"luminance",label:qsTr("明暗层次力度"),hint:qsTr("控制 AI 增强明暗立体感的程度"),min:0,max:3.5,defaultValue:1}
                ]
                readonly property var residualSpecs: residualStack ? [
                    {key:"stackStrength",label:qsTr("叠加强度"),hint:qsTr("0 旁路这一层，1 完整叠加"),min:0,max:1,defaultValue:1},
                    inferenceResidualSpecs[1], inferenceResidualSpecs[2], inferenceResidualSpecs[3],
                    {key:"stackLimit",label:qsTr("变化限制"),hint:qsTr("压低过强的明暗与色彩变化"),min:0,max:1,defaultValue:0},
                    {key:"stackDetail",label:qsTr("细节叠加"),hint:qsTr("优先叠加边缘与纹理"),min:0,max:1,defaultValue:0}
                ] : inferenceResidualSpecs

                readonly property var correctionSpecs: [
                    {key:"hueProtection",label:qsTr("防偏色（色相保护）"),hint:qsTr("防止人物肤色或物体偏黄偏红，保留原色相"),min:0,max:1,defaultValue:1},
                    {key:"chromaProtection",label:qsTr("防过艳（色度保护）"),hint:qsTr("限制过度色彩增艳，保留自然润色"),min:0,max:1,defaultValue:0.75},
                    {key:"neutralProtection",label:qsTr("白墙防染色"),hint:qsTr("防止白墙、白云和灰色区域染上杂色"),min:0,max:1,defaultValue:0},
                    {key:"colorRetention",label:qsTr("原图色彩保留"),hint:qsTr("1.00 为完全保留原图色相与饱和度"),min:0,max:1,defaultValue:0},
                    {key:"luminanceRetention",label:qsTr("原图亮度保留"),hint:qsTr("1.00 为完全保留原图亮度"),min:0,max:1,defaultValue:0},
                    {key:"shadowProtection",label:qsTr("暗部防死黑"),hint:qsTr("减少暗处压死，保留阴影细节"),min:0,max:1,defaultValue:0},
                    {key:"highlightProtection",label:qsTr("防过曝（高光保护）"),hint:qsTr("防止天空、灯光发白刺眼"),min:0,max:1,defaultValue:1},
                    {key:"localCompression",label:qsTr("局部柔化保护"),hint:qsTr("缓和局部过强的明暗与颜色跳变"),min:0,max:1,defaultValue:0.75},
                    {key:"temporalStability",label:qsTr("时域抗闪稳定"),hint:qsTr("播放时减轻细微闪烁；暂停单帧不体现"),min:0,max:1,defaultValue:0.8}
                ]

                function editLayer(key, value) {
                    if (!nrLayer) return
                    veyra.setNrLayerParameter(nrLayer.index, key, value)
                }

                // ---- Upgraded 4-Plane + Z-Wheel 2D Texture Sculpt Pad state ----
                property string padPlane: "sculpt" // sculpt | contrast | chroma | fine
                readonly property var padPlanes: residualStack ? [
                    {
                        id: "contrast", label: qsTr("暗部 × 亮部"),
                        xKey: "darken", xLabel: qsTr("暗部对比"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "brighten", yLabel: qsTr("亮部提亮"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "stackStrength", zLabel: qsTr("叠加强度"), zMin: 0, zMax: 1.0, zStep: 0.05, zDef: 1.0,
                        bl: qsTr("柔和低反差"), tr: qsTr("深邃暗部 / 通透高光")
                    },
                    {
                        id: "chroma", label: qsTr("色彩 × 细节"),
                        xKey: "color", xLabel: qsTr("色彩增艳"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "stackDetail", yLabel: qsTr("细节叠加"), yMin: 0, yMax: 1.0, yDef: 0.0,
                        zKey: "stackLimit", zLabel: qsTr("变化限制"), zMin: 0, zMax: 1.0, zStep: 0.05, zDef: 0.0,
                        bl: qsTr("原色柔和"), tr: qsTr("鲜活色彩 / 边缘锐化")
                    }
                ] : (amdNr ? [
                    {
                        id: "contrast", label: qsTr("暗部 × 亮部"),
                        xKey: "darken", xLabel: qsTr("暗部对比"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "brighten", yLabel: qsTr("亮部提亮"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "total", zLabel: qsTr("总增强力度"), zMin: 0, zMax: 5.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("轻柔过渡"), tr: qsTr("强暗部 / 高光通透")
                    },
                    {
                        id: "chroma", label: qsTr("色彩 × 立体"),
                        xKey: "color", xLabel: qsTr("色彩增艳"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "luminance", yLabel: qsTr("明暗层次"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "intensity", zLabel: qsTr("AI 模型强度"), zMin: 0, zMax: 1.0, zStep: 0.05, zDef: 1.0,
                        bl: qsTr("素雅平顺"), tr: qsTr("浓烈色彩 / 立体光影")
                    },
                    {
                        id: "fine", label: qsTr("光影 × 纹理"),
                        xKey: "fine.tone", xLabel: qsTr("大面光影"), xMin: 0, xMax: 4.0, xDef: 1.0,
                        yKey: "fine.texture", yLabel: qsTr("精细纹理"), yMin: 0, yMax: 4.0, yDef: 1.0,
                        zKey: "fine.clarity", zLabel: qsTr("局部微反差"), zMin: 0, zMax: 4.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("平滑舒展"), tr: qsTr("立体体块 / 锐利材质")
                    }
                ] : [
                    {
                        id: "sculpt", label: qsTr("结构 × 影调"),
                        xKey: "structure", xLabel: qsTr("局部结构"), xMin: 0, xMax: 1.0, xDef: 1.0,
                        yKey: "tone", yLabel: qsTr("局部明暗"), yMin: 0, yMax: 1.0, yDef: 1.0,
                        zKey: "total", zLabel: qsTr("总增强力度"), zMin: 0, zMax: 5.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("柔和 / 轻影调"), tr: qsTr("锐利结构 / 强明暗")
                    },
                    {
                        id: "contrast", label: qsTr("暗部 × 亮部"),
                        xKey: "darken", xLabel: qsTr("暗部对比"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "brighten", yLabel: qsTr("亮部提亮"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "total", zLabel: qsTr("总增强力度"), zMin: 0, zMax: 5.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("轻柔过渡"), tr: qsTr("深邃暗部 / 通透高光")
                    },
                    {
                        id: "chroma", label: qsTr("色彩 × 立体"),
                        xKey: "color", xLabel: qsTr("色彩增艳"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "luminance", yLabel: qsTr("明暗层次"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "intensity", zLabel: qsTr("AI 模型强度"), zMin: 0, zMax: 1.0, zStep: 0.05, zDef: 1.0,
                        bl: qsTr("素雅平顺"), tr: qsTr("浓烈色彩 / 立体光影")
                    },
                    {
                        id: "fine", label: qsTr("光影 × 纹理"),
                        xKey: "fine.tone", xLabel: qsTr("大面光影"), xMin: 0, xMax: 4.0, xDef: 1.0,
                        yKey: "fine.texture", yLabel: qsTr("精细纹理"), yMin: 0, yMax: 4.0, yDef: 1.0,
                        zKey: "fine.clarity", zLabel: qsTr("局部微反差"), zMin: 0, zMax: 4.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("平滑舒展"), tr: qsTr("立体体块 / 锐利材质")
                    }
                ])
                readonly property var activePad: {
                    const hit = padPlanes.find(p => p.id === padPlane)
                    return hit || padPlanes[0]
                }
                function readLayerVal(key, fallback) {
                    if (!nrLayer) return fallback
                    if (key.startsWith("fine.")) {
                        const sub = key.slice(5)
                        return Number(nrLayer.fineTune?.[sub] ?? fallback)
                    }
                    return Number(nrLayer[key] ?? fallback)
                }
                function writePadKey(key, val) {
                    if (!nrLayer) return
                    if (key.startsWith("fine.") && !(nrLayer.fineTune?.enabled ?? false))
                        editLayer("fine.enabled", 1)
                    editLayer(key, val)
                }
                function applyPadAnchor(anchorId) {
                    if (!nrLayer) return
                    if (anchorId === "balanced") {
                        if (!residualStack && !amdNr) { editLayer("structure", 1.0); editLayer("tone", 1.0) }
                        editLayer("darken", 1.0); editLayer("brighten", 1.0)
                        editLayer("color", 1.0)
                        if (!residualStack) { editLayer("luminance", 1.0); editLayer("total", 1.0) }
                        else { editLayer("stackStrength", 1.0); editLayer("stackDetail", 0.0); editLayer("stackLimit", 0.0) }
                    } else if (anchorId === "cinema") {
                        if (!residualStack && !amdNr) { editLayer("structure", 0.88); editLayer("tone", 1.0) }
                        editLayer("darken", 1.35); editLayer("brighten", 1.10); editLayer("color", 1.15)
                        if (!residualStack) { editLayer("luminance", 1.25); editLayer("total", 1.15) }
                    } else if (anchorId === "crisp") {
                        if (!residualStack && !amdNr) { editLayer("structure", 1.0); editLayer("tone", 0.92) }
                        editLayer("darken", 1.10); editLayer("brighten", 1.25); editLayer("color", 1.12)
                        if (!residualStack) { editLayer("luminance", 1.15); editLayer("total", 1.35) }
                        else { editLayer("stackDetail", 0.45) }
                    } else if (anchorId === "portrait") {
                        if (!residualStack && !amdNr) { editLayer("structure", 0.65); editLayer("tone", 0.85); editLayer("skin", 0.72) }
                        editLayer("darken", 0.85); editLayer("brighten", 1.05); editLayer("color", 0.95)
                        if (!residualStack) { editLayer("luminance", 0.90); editLayer("total", 0.95) }
                    }
                }

                // ---- Veyra Original Neural Engine Sculpting state ----
                property var labAxes: []
                property var labAxisMap: ({})
                property string labStatus: ""

                function refreshLab() {
                    if (!nrLayer || labModel <= 0) {
                        labAxes = []
                        labAxisMap = ({})
                        labStatus = ""
                        return
                    }
                    labAxes = veyra.nrModelLabAxes(nrLayer.index, labModel)
                    labAxisMap = Neural.indexAxes(labAxes)
                    labStatus = veyra.nrModelLabStatus(labModel)
                }
                Component.onCompleted: { updateAutoReason(); refreshLab() }
                onNrLayerChanged: { updateAutoReason(); refreshLab() }
                onLabModelChanged: refreshLab()
                Connections {
                    target: veyra
                    function onNrLayersChanged() { frame.updateAutoReason(); frame.refreshLab() }
                    function onSettingsChanged() { frame.updateAutoReason() }
                    function onChainChanged() { frame.updateAutoReason() }
                    function onSnapshotChanged() { if (frame.labModel > 0) frame.labStatus = veyra.nrModelLabStatus(frame.labModel) }
                    function onNrLabPreviewChanged() { if (frame.labModel > 0) frame.labStatus = veyra.nrModelLabStatus(frame.labModel) }
                }

                readonly property int editedNeuralCount: labModel > 0 ? Neural.countEditedSculpt(labModel, labAxisMap) : 0

                // Translated layout of the 5 Depth EQ bands. Depends on the model only:
                // the values live in eqBandValues, so a live preview refresh (every
                // drag tick re-reads labAxisMap) never rebuilds the faders mid-drag.
                readonly property var eqBandsSpec: {
                    const raw = Neural.depthBands(labModel)
                    const meta = {
                        shallow: { title: qsTr("浅层微结构"), sub: qsTr("表层锐度与边沿") },
                        mid:     { title: qsTr("中层材质"),   sub: qsTr("质感过渡与体积") },
                        context: { title: qsTr("全局语境"),   sub: qsTr("场景氛围与关联") },
                        deep:    { title: qsTr("深层光影"),   sub: qsTr("大面影调重建") },
                        crisp:   { title: qsTr("末层锐度"),   sub: qsTr("终帧清晰还原") }
                    }
                    return raw.map(b => ({
                        key: b.key,
                        ids: b.ids,
                        title: meta[b.key].title,
                        sub: meta[b.key].sub
                    }))
                }
                readonly property var eqBandValues: {
                    const out = {}
                    const raw = Neural.depthBands(labModel)
                    for (let i = 0; i < raw.length; ++i)
                        out[raw[i].key] = Neural.readBandValue(raw[i], labAxisMap)
                    return out
                }

                // Translated metadata for the 12 Veyra-original high-impact core controls
                readonly property var neuralControlsMeta: ({
                    semantic:        { label: qsTr("全局语义重塑"), hint: qsTr("驱动网络全局理解与材质重构力度（最强画质主轴）") },
                    tension:         { label: qsTr("特征张力强度"), hint: qsTr("增强非线性细节与画面层次冲击力") },
                    sourceAnchor:    { label: qsTr("源画锚定比例"), hint: qsTr("越高越贴近原游戏纹理，越低越偏向 AI 重绘") },
                    baseLighting:    { label: qsTr("底层光影深度"), hint: qsTr("调节模型全分辨率基础明暗与环境光氛围") },
                    rgbGain:         { label: qsTr("色彩输出增益"), hint: qsTr("控制神经网络解码输出的整体色彩与反差力度") },
                    chromaBias:      { label: qsTr("色彩倾向偏移"), hint: qsTr("正向更浓郁鲜活，负向更素雅克制") },
                    lumaBias:        { label: qsTr("明暗倾向偏移"), hint: qsTr("正向整体提亮通透，负向加深暗部影调") },
                    toneStyleBias:   { label: qsTr("影调风格偏移"), hint: qsTr("在网络内部偏移整体对比与风格曲线") },
                    detailPass:      { label: qsTr("多尺度纹理贯通"), hint: qsTr("联动多级跳跃连接，控制原图精细结构透传比例") },
                    temporalInertia: { label: qsTr("时域历史惯性"), hint: qsTr("提高更稳抗闪烁，降低则快速镜头响应更利落") },
                    grainFloor:      { label: qsTr("神经噪点容忍度"), hint: qsTr("权衡画面降噪平滑与胶片颗粒纹理保留") },
                    edgeMaskWeight:  { label: qsTr("边缘与遮罩权重"), hint: qsTr("调节模型对轮廓边缘及人像/前景遮罩的敏感度") }
                })

                // Slider rows of one control group. Layout only: each row reads its
                // value from labAxisMap itself, so refreshing the map after a live
                // preview commit does not rebuild the rows (that ended every drag
                // after its first 110 ms update).
                function neuralSpecsForGroup(grpId) {
                    const all = Neural.coreControlMaps(labModel)
                    const out = []
                    for (let i = 0; i < all.length; ++i) {
                        const c = all[i]
                        if (c.group !== grpId) continue
                        const m = neuralControlsMeta[c.key] || { label: c.key, hint: "" }
                        out.push({
                            spec: c,
                            key: c.key,
                            label: m.label,
                            hint: m.hint,
                            min: c.min,
                            max: c.max,
                            defaultValue: c.neutral
                        })
                    }
                    return out
                }
                readonly property var neuralBackboneSpecs: neuralSpecsForGroup(0)
                readonly property var neuralToneSpecs: neuralSpecsForGroup(1)
                readonly property var neuralStructureSpecs: neuralSpecsForGroup(2)

                function commitNeuralControl(ctrlSpec, val, preview) {
                    if (!nrLayer || labModel <= 0) return
                    if (!(nrLayer.labEnabled ?? false))
                        veyra.setNrModelLabEnabled(nrLayer.index, labModel, true)
                    const edits = Neural.buildControlEdits(ctrlSpec, val)
                    if (edits.length > 0) veyra.setNrModelLabAxesBatch(nrLayer.index, labModel, edits, preview === true)
                }
                function commitNeuralBand(bandKey, val, preview) {
                    if (!nrLayer || labModel <= 0) return
                    if (!(nrLayer.labEnabled ?? false))
                        veyra.setNrModelLabEnabled(nrLayer.index, labModel, true)
                    const band = Neural.depthBands(labModel).find(b => b.key === bandKey)
                    if (!band) return
                    const edits = Neural.buildBandEdits(band, val)
                    if (edits.length > 0) veyra.setNrModelLabAxesBatch(nrLayer.index, labModel, edits, preview === true)
                }
                function applyNeuralPreset(presetId) {
                    if (!nrLayer || labModel <= 0) return
                    if (presetId === "default") {
                        veyra.resetNrModelLab(nrLayer.index, labModel, -1)
                        return
                    }
                    if (!(nrLayer.labEnabled ?? false))
                        veyra.setNrModelLabEnabled(nrLayer.index, labModel, true)
                    const edits = Neural.buildPresetEdits(labModel, presetId)
                    if (edits.length > 0) veyra.setNrModelLabAxesBatch(nrLayer.index, labModel, edits)
                }

                // Reusable studio card & slider row components
                component StudioSectionCard: Rectangle {
                    id: scard
                    property string title: ""
                    property string subtitle: ""
                    default property alias body: scardBody.data
                    Layout.fillWidth: true
                    implicitHeight: scardCol.implicitHeight + 24
                    radius: Theme.rCard
                    color: Theme.card
                    border.width: 1
                    border.color: Theme.stroke
                    ColumnLayout {
                        id: scardCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 12
                        spacing: 8
                        RowLayout {
                            visible: scard.title.length > 0
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: scard.title
                                color: Theme.t1
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsBody
                                font.weight: Font.DemiBold
                            }
                            Text {
                                visible: scard.subtitle.length > 0
                                text: scard.subtitle
                                color: Theme.t3
                                font.family: Theme.fontUi
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                        Rectangle {
                            visible: scard.title.length > 0
                            Layout.fillWidth: true
                            height: 1
                            color: Theme.stroke
                        }
                        ColumnLayout {
                            id: scardBody
                            Layout.fillWidth: true
                            spacing: 6
                        }
                    }
                }

                component StudioSliderRow: VRow {
                    id: sRow
                    required property var spec
                    required property double amount
                    signal edited(double val)
                    property bool live: true
                    property int liveInterval: 40
                    property int decimals: 2
                    property real sliderWidth: 146
                    readonly property bool dragging: sRowSlider.dragging
                    label: spec.label
                    hint: spec.hint ?? ""
                    value: (sRowSlider.dragging ? sRowSlider.dragValue : amount).toFixed(decimals)
                    VSlider {
                        id: sRowSlider
                        valueFromModel: true
                        live: sRow.live
                        liveInterval: sRow.liveInterval
                        inputDecimals: sRow.decimals
                        resettable: true
                        defaultValue: sRow.spec.defaultValue ?? 1
                        implicitWidth: sRow.sliderWidth
                        from: sRow.spec.min
                        to: sRow.spec.max
                        value: sRow.amount
                        onMoved: v => { if (sRow.visible && sRow.enabled) sRow.edited(v) }
                    }
                }

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    // ---- Top Draggable Studio Header ----
                    Rectangle {
                        Layout.fillWidth: true
                        height: 50
                        color: Theme.card
                        Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Theme.stroke }
                        MouseArea {
                            anchors.fill: parent
                            onPressed: win.startSystemMove()
                            onDoubleClicked: win.visibility === Window.Maximized ? win.showNormal() : win.showMaximized()
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 12
                            spacing: 10

                            Rectangle {
                                width: 26; height: 26; radius: 7
                                color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.16)
                                border.width: 1
                                border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35)
                                VIcon { anchors.centerIn: parent; name: "sparkles"; size: 14; color: Theme.accent }
                            }
                            Text {
                                text: qsTr("NR 画质精调工作台")
                                color: Theme.t1
                                font.family: Theme.fontUi
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }

                            // Layer Switcher Pills
                            Row {
                                spacing: 4
                                Repeater {
                                    model: win.allLayers
                                    delegate: VButton {
                                        required property var modelData
                                        required property int index
                                        readonly property bool active: frame.hasLayer && modelData.index === frame.nrLayer.index
                                        text: (modelData.residualStack ? qsTr("残差层 ") : qsTr("NR 层 ")) + (index + 1)
                                              + (modelData.enabled === false ? qsTr("（关）") : "")
                                        primary: active
                                        ghost: !active
                                        fontSize: Theme.fsSmall
                                        onClicked: win.targetNodeIndex = modelData.index
                                    }
                                }
                            }

                            Item { Layout.fillWidth: true }

                            // Hold-to-Compare Original tactile button
                            Rectangle {
                                id: holdOrigBtn
                                implicitWidth: holdOrigRow.implicitWidth + 18
                                implicitHeight: 28
                                radius: Theme.rCtl
                                color: holdOrigArea.pressed ? Theme.accent : Theme.card2
                                border.width: 1
                                border.color: holdOrigArea.pressed ? Theme.accent : Theme.stroke2
                                Row {
                                    id: holdOrigRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    VIcon { name: "eye"; size: 12; color: holdOrigArea.pressed ? Theme.accentInk : Theme.t2; anchors.verticalCenter: parent.verticalCenter }
                                    Text {
                                        text: qsTr("按住对比原画")
                                        color: holdOrigArea.pressed ? Theme.accentInk : Theme.t1
                                        font.family: Theme.fontUi
                                        font.pixelSize: Theme.fsSmall
                                    }
                                }
                                MouseArea {
                                    id: holdOrigArea
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onPressed: veyra.holdOriginal(true)
                                    onReleased: veyra.holdOriginal(false)
                                    onCanceled: veyra.holdOriginal(false)
                                }
                            }

                            VButton {
                                text: qsTr("恢复默认")
                                ghost: true
                                fontSize: Theme.fsSmall
                                enabled: frame.hasLayer
                                onClicked: if (frame.hasLayer) veyra.resetNrLayer(frame.nrLayer.index)
                            }
                            VButton {
                                icon: true
                                iconName: "pin"
                                ghost: !win.pinned
                                primary: win.pinned
                                tip: win.pinned ? qsTr("取消置顶") : qsTr("窗口置顶")
                                onClicked: win.pinnedToggled(!win.pinned)
                            }
                            VButton {
                                icon: true
                                iconName: "x"
                                ghost: true
                                tip: qsTr("关闭工作台")
                                onClicked: win.hide()
                            }
                        }
                    }

                    // ---- Empty State ----
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !frame.hasLayer
                        Column {
                            anchors.centerIn: parent
                            spacing: 12
                            VIcon { anchors.horizontalCenter: parent.horizontalCenter; name: "sparkles"; size: 30; color: Theme.accent }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: qsTr("当前效果链中没有 NR 画质增强层")
                                color: Theme.t1
                                font.family: Theme.fontUi
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: qsTr("添加一层 NR 画质增强后，即可在此工作台实时精调全部画质与神经引擎参数。")
                                color: Theme.t3
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsSmall
                            }
                            VButton {
                                anchors.horizontalCenter: parent.horizontalCenter
                                primary: true
                                iconName: "plus"
                                text: qsTr("添加 NR 画质增强层")
                                onClicked: {
                                    const idx = veyra.addEffect("nr")
                                    if (idx >= 0) win.targetNodeIndex = idx
                                }
                            }
                        }
                    }

                    // ---- Main Split: Left Studio Sidebar + Right Content Canvas ----
                    // Instantiate workspaces lazily only while an NR layer exists so null-layer
                    // bindings never throw TypeError when the chain is temporarily empty.
                    Loader {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        active: frame.hasLayer
                        visible: active
                        sourceComponent: RowLayout {
                            spacing: 0

                        // Left Navigation Rail
                        Rectangle {
                            Layout.preferredWidth: 196
                            Layout.fillHeight: true
                            color: Theme.bgOuter
                            Rectangle { anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right; width: 1; color: Theme.stroke }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 4

                                Text {
                                    Layout.leftMargin: 8
                                    Layout.topMargin: 2
                                    Layout.bottomMargin: 4
                                    text: qsTr("工作区")
                                    color: Theme.t3
                                    font.family: Theme.fontUi
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }

                                Repeater {
                                    model: [
                                        { id: "core",     icon: "wand",    title: qsTr("质感工作台"), sub: qsTr("2D 触控板 · 核心与肤质"), badge: "" },
                                        { id: "detail",   icon: "sliders", title: qsTr("光影与分频"), sub: qsTr("残差力度 · 13 项分频"),   badge: (frame.nrLayer?.fineTune?.enabled ? qsTr("开") : "") },
                                        { id: "guard",    icon: "shield",  title: qsTr("护栏与抗闪"), sub: qsTr("9 项防失真 · 时域稳定"),  badge: (frame.nrLayer?.correctionEnabled ? qsTr("开") : "") },
                                        { id: "neural",   icon: "cpu",     title: qsTr("神经引擎调谐"), sub: qsTr("12 项主控 · 5 段 EQ"),   badge: (frame.editedNeuralCount > 0 ? String(frame.editedNeuralCount) : "") },
                                        { id: "pipeline", icon: "layers",  title: qsTr("管线与运行"), sub: qsTr("版本 · 分辨率 · 光流"),   badge: "" }
                                    ]
                                    delegate: Item {
                                        id: navItem
                                        required property var modelData
                                        readonly property bool selected: win.activeSection === modelData.id
                                        readonly property bool dimmed: modelData.id === "neural" && (frame.residualStack || frame.labModel <= 0)
                                        Layout.fillWidth: true
                                        height: 48

                                        Rectangle {
                                            anchors.fill: parent
                                            radius: Theme.rCtl
                                            color: navItem.selected
                                                   ? (Theme.light ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.12) : Theme.card2)
                                                   : (navHover.hovered ? Theme.tint(0.05) : "transparent")
                                            border.width: navItem.selected ? 1 : 0
                                            border.color: navItem.selected ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.42) : "transparent"
                                        }
                                        // Accent left indicator pill
                                        Rectangle {
                                            visible: navItem.selected
                                            anchors.left: parent.left
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 3; height: 22; radius: 2
                                            color: Theme.accent
                                        }
                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 12
                                            anchors.rightMargin: 10
                                            spacing: 10
                                            opacity: navItem.dimmed ? 0.45 : 1.0
                                            VIcon {
                                                name: navItem.modelData.icon
                                                size: 15
                                                color: navItem.selected ? Theme.accent : Theme.t2
                                            }
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 1
                                                Text {
                                                    text: navItem.modelData.title
                                                    color: navItem.selected ? Theme.t1 : Theme.t2
                                                    font.family: Theme.fontUi
                                                    font.pixelSize: 12
                                                    font.weight: navItem.selected ? Font.DemiBold : Font.Medium
                                                    elide: Text.ElideRight
                                                    Layout.fillWidth: true
                                                }
                                                Text {
                                                    text: navItem.modelData.sub
                                                    color: Theme.t3
                                                    font.family: Theme.fontUi
                                                    font.pixelSize: 10
                                                    elide: Text.ElideRight
                                                    Layout.fillWidth: true
                                                }
                                            }
                                            Rectangle {
                                                visible: navItem.modelData.badge.length > 0
                                                implicitWidth: Math.max(20, badgeText.implicitWidth + 10)
                                                implicitHeight: 18
                                                radius: 9
                                                color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.18)
                                                Text {
                                                    id: badgeText
                                                    anchors.centerIn: parent
                                                    text: navItem.modelData.badge
                                                    color: Theme.accent
                                                    font.family: Theme.fontMono
                                                    font.pixelSize: 10
                                                    font.weight: Font.DemiBold
                                                }
                                            }
                                        }
                                        HoverHandler { id: navHover; cursorShape: Qt.PointingHandCursor }
                                        TapHandler { onTapped: win.activeSection = navItem.modelData.id }
                                    }
                                }

                                Item { Layout.fillHeight: true }

                                // Compact Layer Live Summary Card at bottom of sidebar
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: summaryCol.implicitHeight + 20
                                    radius: Theme.rCard
                                    color: Theme.card
                                    border.width: 1
                                    border.color: Theme.stroke
                                    ColumnLayout {
                                        id: summaryCol
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 10
                                        spacing: 6
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Text {
                                                text: frame.residualStack ? qsTr("残差层 %1").arg(win.activeLayerOrdinal) : qsTr("NR 层 %1").arg(win.activeLayerOrdinal)
                                                color: Theme.t1
                                                font.family: Theme.fontUi
                                                font.pixelSize: 12
                                                font.weight: Font.DemiBold
                                            }
                                            Item { Layout.fillWidth: true }
                                            VSwitch {
                                                checked: frame.hasLayer && (frame.nrLayer.enabled !== false)
                                                onToggled: on => { if (frame.hasLayer) veyra.setEffectEnabled(frame.nrLayer.index, on) }
                                            }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                            text: frame.residualStack
                                                  ? qsTr("复用上游 NR（零推理）")
                                                  : (frame.amdNr ? qsTr("AMD NR · %1").arg(frame.sizeLabel)
                                                                 : qsTr("模型 %1 · %2").arg(frame.labModel === 1 ? "A" : frame.labModel === 2 ? "B" : "NR").arg(frame.sizeLabel))
                                            color: Theme.t3
                                            font.family: Theme.fontUi
                                            font.pixelSize: 11
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            visible: !frame.residualStack
                                            text: qsTr("总增强力度 %1 · 模型强度 %2")
                                                  .arg(Number(frame.nrLayer?.total ?? 1).toFixed(2))
                                                  .arg(Number(frame.nrLayer?.intensity ?? 1).toFixed(2))
                                            color: Theme.t2
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                        }
                                    }
                                }
                            }
                        }

                        // Right Active Workspace Area
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            // =========================================================================
                            // WORKSPACE 1: 质感工作台 (Upgraded 4-Plane 2D Pad + Core Sculpting + Skin)
                            // =========================================================================
                            Flickable {
                                anchors.fill: parent
                                visible: win.activeSection === "core"
                                contentWidth: width
                                contentHeight: coreGrid.implicitHeight + 32
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: VScrollBar {}

                                GridLayout {
                                    id: coreGrid
                                    x: 16; y: 16
                                    width: parent.width - 32
                                    columns: parent.width >= 760 ? 2 : 1
                                    columnSpacing: 14
                                    rowSpacing: 12

                                    // Left Hero: Upgraded Multi-Plane 2D Texture Sculpt Pad
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignTop
                                        spacing: 12

                                        Rectangle {
                                            Layout.fillWidth: true
                                            implicitHeight: 416
                                            radius: Theme.rCard
                                            color: Theme.card
                                            border.width: 1
                                            border.color: Theme.stroke

                                            ColumnLayout {
                                                anchors.fill: parent
                                                anchors.margins: 12
                                                spacing: 10

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 8
                                                    Text {
                                                        text: qsTr("多平面 2D 质感触控板")
                                                        color: Theme.t1
                                                        font.family: Theme.fontUi
                                                        font.pixelSize: Theme.fsBody
                                                        font.weight: Font.DemiBold
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                    Text {
                                                        text: qsTr("滚轮：%1 %2")
                                                              .arg(frame.activePad.zLabel)
                                                              .arg(frame.readLayerVal(frame.activePad.zKey, frame.activePad.zDef).toFixed(2))
                                                        color: Theme.accent
                                                        font.family: Theme.fontMono
                                                        font.pixelSize: 11
                                                    }
                                                    VButton {
                                                        text: qsTr("平面归位")
                                                        ghost: true
                                                        fontSize: Theme.fsSmall
                                                        onClicked: {
                                                            frame.writePadKey(frame.activePad.xKey, frame.activePad.xDef)
                                                            frame.writePadKey(frame.activePad.yKey, frame.activePad.yDef)
                                                        }
                                                    }
                                                }

                                                // Plane switcher pills
                                                VSeg {
                                                    objectName: "nr-pad-planes"
                                                    Layout.fillWidth: true
                                                    options: frame.padPlanes.map(p => ({ id: p.id, label: p.label }))
                                                    current: frame.activePad.id
                                                    onPicked: id => frame.padPlane = id
                                                }

                                                // Interactive XY Pad Surface
                                                Item {
                                                    id: padBox
                                                    Layout.fillWidth: true
                                                    Layout.fillHeight: true
                                                    readonly property var p: frame.activePad
                                                    readonly property double curXVal: frame.readLayerVal(p.xKey, p.xDef)
                                                    readonly property double curYVal: frame.readLayerVal(p.yKey, p.yDef)
                                                    readonly property double normX: Math.max(0, Math.min(1, (curXVal - p.xMin) / Math.max(0.001, p.xMax - p.xMin)))
                                                    readonly property double normY: Math.max(0, Math.min(1, (curYVal - p.yMin) / Math.max(0.001, p.yMax - p.yMin)))
                                                    readonly property double defNormX: Math.max(0, Math.min(1, (p.xDef - p.xMin) / Math.max(0.001, p.xMax - p.xMin)))
                                                    readonly property double defNormY: Math.max(0, Math.min(1, (p.yDef - p.yMin) / Math.max(0.001, p.yMax - p.yMin)))

                                                    Rectangle {
                                                        anchors.fill: parent
                                                        radius: Theme.rCtl
                                                        color: Theme.card2
                                                        border.width: 1
                                                        border.color: Theme.stroke2
                                                        clip: true

                                                        // Subtle studio mood quadrant glow
                                                        Rectangle {
                                                            anchors.fill: parent
                                                            gradient: Gradient {
                                                                orientation: Gradient.Horizontal
                                                                GradientStop { position: 0.0; color: Qt.rgba(0.30, 0.52, 0.96, Theme.light ? 0.07 : 0.09) }
                                                                GradientStop { position: 0.5; color: "transparent" }
                                                                GradientStop { position: 1.0; color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.light ? 0.10 : 0.13) }
                                                            }
                                                        }

                                                        // Grid lines
                                                        Repeater {
                                                            model: [0.25, 0.5, 0.75]
                                                            delegate: Rectangle {
                                                                required property double modelData
                                                                x: parent.width * modelData; y: 0; width: 1; height: parent.height
                                                                color: Theme.tint(0.07)
                                                            }
                                                        }
                                                        Repeater {
                                                            model: [0.25, 0.5, 0.75]
                                                            delegate: Rectangle {
                                                                required property double modelData
                                                                x: 0; y: parent.height * modelData; width: parent.width; height: 1
                                                                color: Theme.tint(0.07)
                                                            }
                                                        }

                                                        // Neutral anchor diamond marker
                                                        Rectangle {
                                                            width: 8; height: 8; radius: 4
                                                            x: padBox.defNormX * (parent.width - 18) + 5
                                                            y: (1 - padBox.defNormY) * (parent.height - 18) + 5
                                                            color: "transparent"
                                                            border.width: 1.5
                                                            border.color: Theme.tint(0.35)
                                                        }

                                                        // Crosshair
                                                        Rectangle {
                                                            x: Math.round(padBox.normX * (parent.width - 18) + 9)
                                                            y: 0; width: 1; height: parent.height
                                                            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.42)
                                                        }
                                                        Rectangle {
                                                            x: 0
                                                            y: Math.round((1 - padBox.normY) * (parent.height - 18) + 9)
                                                            width: parent.width; height: 1
                                                            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.42)
                                                        }

                                                        // Outer glow halo & crisp handle
                                                        Rectangle {
                                                            width: padArea.pressed ? 34 : 28
                                                            height: width; radius: width / 2
                                                            x: padBox.normX * (parent.width - 18) + 9 - width / 2
                                                            y: (1 - padBox.normY) * (parent.height - 18) + 9 - height / 2
                                                            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.24)
                                                            Behavior on width { NumberAnimation { duration: 120 } }
                                                        }
                                                        Rectangle {
                                                            width: 16; height: 16; radius: 8
                                                            x: padBox.normX * (parent.width - 18) + 1
                                                            y: (1 - padBox.normY) * (parent.height - 18) + 1
                                                            color: Theme.accent
                                                            border.width: 2.5
                                                            border.color: "#FFFFFF"
                                                        }

                                                        // Corner semantic cues (top-right shifted left so the default (1.0,1.0) handle never overlaps text)
                                                        Text { anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 8; text: padBox.p.bl; color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 10 }
                                                        Text { anchors.right: parent.right; anchors.top: parent.top; anchors.topMargin: 8; anchors.rightMargin: 28; text: padBox.p.tr; color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 10 }

                                                        // Live coordinate readout pill
                                                        Rectangle {
                                                            anchors.left: parent.left; anchors.top: parent.top; anchors.margins: 8
                                                            implicitWidth: coordTxt.implicitWidth + 12
                                                            implicitHeight: 20; radius: 6
                                                            color: Theme.popover
                                                            border.width: 1; border.color: Theme.stroke
                                                            Text {
                                                                id: coordTxt
                                                                anchors.centerIn: parent
                                                                text: padBox.p.xLabel + " " + padBox.curXVal.toFixed(2) + " · " + padBox.p.yLabel + " " + padBox.curYVal.toFixed(2)
                                                                color: Theme.t1
                                                                font.family: Theme.fontMono
                                                                font.pixelSize: 10
                                                            }
                                                        }

                                                        MouseArea {
                                                            id: padArea
                                                            objectName: "nr-studio-pad"
                                                            anchors.fill: parent
                                                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                                                            cursorShape: Qt.CrossCursor
                                                            // A two-axis drag: keep it from turning into a page scroll.
                                                            preventStealing: true
                                                            function applyPos(mx, my) {
                                                                const nx = Math.max(0, Math.min(1, mx / Math.max(1, width)))
                                                                const ny = Math.max(0, Math.min(1, 1 - my / Math.max(1, height)))
                                                                const vx = Math.round((padBox.p.xMin + nx * (padBox.p.xMax - padBox.p.xMin)) * 100) / 100
                                                                const vy = Math.round((padBox.p.yMin + ny * (padBox.p.yMax - padBox.p.yMin)) * 100) / 100
                                                                frame.writePadKey(padBox.p.xKey, vx)
                                                                frame.writePadKey(padBox.p.yKey, vy)
                                                            }
                                                            onPressed: m => {
                                                                if (m.button === Qt.RightButton) {
                                                                    frame.writePadKey(padBox.p.xKey, padBox.p.xDef)
                                                                    frame.writePadKey(padBox.p.yKey, padBox.p.yDef)
                                                                } else {
                                                                    applyPos(m.x, m.y)
                                                                }
                                                            }
                                                            onPositionChanged: m => { if (pressed && (m.buttons & Qt.LeftButton)) applyPos(m.x, m.y) }
                                                            onDoubleClicked: {
                                                                frame.writePadKey(padBox.p.xKey, padBox.p.xDef)
                                                                frame.writePadKey(padBox.p.yKey, padBox.p.yDef)
                                                            }
                                                            onWheel: w => {
                                                                const dir = w.angleDelta.y > 0 ? 1 : -1
                                                                const curZ = frame.readLayerVal(padBox.p.zKey, padBox.p.zDef)
                                                                const nextZ = Math.max(padBox.p.zMin, Math.min(padBox.p.zMax, Math.round((curZ + dir * padBox.p.zStep) * 100) / 100))
                                                                frame.writePadKey(padBox.p.zKey, nextZ)
                                                                w.accepted = true
                                                            }
                                                        }
                                                    }
                                                }

                                                // 4 Quick Hand-Feel Anchors (bordered pill chips so affordance is unmistakable)
                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 6
                                                    Text { text: qsTr("快捷手感"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11 }
                                                    Repeater {
                                                        model: [
                                                            { id: "balanced", label: qsTr("原厂均衡") },
                                                            { id: "cinema",   label: qsTr("影院深邃") },
                                                            { id: "crisp",    label: qsTr("通透锐利") },
                                                            { id: "portrait", label: qsTr("柔和人像") }
                                                        ]
                                                        delegate: VButton {
                                                            required property var modelData
                                                            text: modelData.label
                                                            fontSize: Theme.fsSmall
                                                            implicitHeight: 26
                                                            onClicked: frame.applyPadAnchor(modelData.id)
                                                        }
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                }
                                            }
                                        }
                                    }

                                    // Right Column: Core Sculpting + Portrait Skin & HUD Protection
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignTop
                                        spacing: 12

                                        StudioSectionCard {
                                            title: qsTr("核心塑形主控")
                                            subtitle: frame.residualStack ? qsTr("低成本残差层") : qsTr("实时生效 · 零重建")
                                            StudioSliderRow {
                                                visible: !frame.residualStack
                                                spec: ({ key: "total", label: qsTr("总增强力度"), hint: qsTr("整体倍率（最高 5.00，默认 1.00）"), min: 0, max: 5, defaultValue: 1 })
                                                amount: frame.nrLayer.total ?? 1
                                                onEdited: v => frame.editLayer("total", v)
                                            }
                                            StudioSliderRow {
                                                visible: frame.residualStack
                                                spec: ({ key: "stackStrength", label: qsTr("叠加强度"), hint: qsTr("0 旁路此层，1 完整叠加"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.stackStrength ?? 1
                                                onEdited: v => frame.editLayer("stackStrength", v)
                                            }
                                            StudioSliderRow {
                                                visible: !frame.residualStack
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                spec: ({ key: "intensity", label: qsTr("AI 模型强度"), hint: qsTr("神经网络干预深度（0.00–1.00）"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.intensity ?? 1
                                                onEdited: v => frame.editLayer("intensity", v)
                                            }
                                            VRow {
                                                visible: !frame.residualStack && !frame.amdNr
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                label: qsTr("画面基调预设")
                                                hint: qsTr("切换模型原生风格倾向（0 自然写实 · 1 影院立体 · 2 通透鲜活）")
                                                VSeg {
                                                    options: [
                                                        { id: "0", label: qsTr("自然写实") },
                                                        { id: "1", label: qsTr("影院立体") },
                                                        { id: "2", label: qsTr("通透鲜活") }
                                                    ]
                                                    current: String(frame.nrLayer.style ?? 0)
                                                    onPicked: id => frame.editLayer("style", Number(id))
                                                }
                                            }
                                            StudioSliderRow {
                                                visible: !frame.residualStack && !frame.amdNr
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                spec: ({ key: "tone", label: qsTr("局部明暗"), hint: qsTr("模型内局部明暗反差塑造"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.tone ?? 1
                                                onEdited: v => frame.editLayer("tone", v)
                                            }
                                            StudioSliderRow {
                                                visible: !frame.residualStack && !frame.amdNr
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                spec: ({ key: "structure", label: qsTr("局部结构"), hint: qsTr("模型内纹理与几何结构刻画"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.structure ?? 1
                                                onEdited: v => frame.editLayer("structure", v)
                                            }
                                        }

                                        StudioSectionCard {
                                            visible: !frame.residualStack && !frame.amdNr
                                            enabled: frame.runtimeAvailable
                                            opacity: enabled ? 1 : 0.45
                                            title: qsTr("人像肤质与文字保护")
                                            VRow {
                                                label: qsTr("人像肤质精修")
                                                hint: (frame.nrLayer.skin >= 0)
                                                      ? qsTr("已自动联动智能遮罩（UseAutoMask=1），实时作用于人物皮肤")
                                                      : qsTr("关闭时交由模型自动处理；开启后精细控制皮肤质感")
                                                VSwitch {
                                                    checked: frame.nrLayer.skin >= 0
                                                    onToggled: on => frame.editLayer("skin", on ? 1.0 : -1.0)
                                                }
                                            }
                                            StudioSliderRow {
                                                visible: frame.nrLayer.skin >= 0
                                                spec: ({ key: "skin", label: qsTr("肤质质感强度"), hint: qsTr("低值更柔和细腻，1.00 标准，高值保留更多皮肤微纹理"), min: 0, max: 2, defaultValue: 1 })
                                                amount: Math.max(0, frame.nrLayer.skin)
                                                onEdited: v => frame.editLayer("skin", v)
                                            }
                                            VRow {
                                                label: qsTr("手动强制智能遮罩")
                                                hint: qsTr("开启人像肤质精修时已自动生效；也可单独开启供前景/背景识别")
                                                VSwitch {
                                                    checked: frame.nrLayer.autoMask || frame.nrLayer.skin >= 0
                                                    enabled: !(frame.nrLayer.skin >= 0)
                                                    opacity: enabled ? 1 : 0.65
                                                    onToggled: on => frame.editLayer("autoMask", on ? 1 : 0)
                                                }
                                            }
                                            VRow {
                                                label: qsTr("界面文字防涂抹")
                                                hint: qsTr("保护游戏 HUD 与细小字幕边缘清晰度")
                                                VSwitch {
                                                    checked: frame.nrLayer.uiCorrection ?? false
                                                    onToggled: on => frame.editLayer("uiCorrection", on ? 1 : 0)
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // =========================================================================
                            // WORKSPACE 2: 光影与分频 (Residual Intensities + WebPad + Full 13-Param FineTune)
                            // =========================================================================
                            Flickable {
                                anchors.fill: parent
                                visible: win.activeSection === "detail"
                                contentWidth: width
                                contentHeight: detailGrid.implicitHeight + 32
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: VScrollBar {}

                                GridLayout {
                                    id: detailGrid
                                    x: 16; y: 16
                                    width: parent.width - 32
                                    columns: parent.width >= 760 ? 2 : 1
                                    columnSpacing: 14
                                    rowSpacing: 12

                                    // Left: Residual Power (List + WebPad)
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignTop
                                        spacing: 12

                                        StudioSectionCard {
                                            title: qsTr("AI 细节力度（残差塑形）")
                                            subtitle: qsTr("总力度上限 5.00 · 支持蛛网图联动")
                                            VRow {
                                                label: qsTr("视图模式")
                                                VSeg {
                                                    options: [{ id: "list", label: qsTr("滑条列表") }, { id: "web", label: qsTr("蛛网图") }]
                                                    current: frame.residualWeb ? "web" : "list"
                                                    onPicked: id => veyra.setPreference("nrResidualView", id)
                                                }
                                            }
                                            Repeater {
                                                model: frame.residualSpecs
                                                delegate: StudioSliderRow {
                                                    required property var modelData
                                                    visible: !frame.residualWeb || modelData.key === "total" || modelData.key === "stackStrength"
                                                    spec: modelData
                                                    amount: frame.nrLayer[modelData.key] ?? modelData.defaultValue
                                                    onEdited: v => frame.editLayer(modelData.key, v)
                                                }
                                            }
                                            NrWebPad {
                                                Layout.fillWidth: true
                                                visible: frame.residualWeb
                                                identity: "studio-res:" + frame.nrLayer.index + ":" + frame.nrLayer.runtime + ":" + frame.residualStack
                                                axes: frame.residualSpecs.slice(1)
                                                values: frame.nrLayer
                                                onEdited: (k, v) => frame.editLayer(k, v)
                                            }
                                        }
                                    }

                                    // Right: Full 13-Param Multi-band Fine Tune
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignTop
                                        spacing: 12

                                        StudioSectionCard {
                                            title: qsTr("分区光影与分频微调（13 项）")
                                            subtitle: qsTr("4K 自动等比放大分离半径")
                                            VRow {
                                                label: qsTr("启用分区与分频微调")
                                                hint: qsTr("独立控制暗/中/高三区响应、三频段质感与安全上限")
                                                VSwitch {
                                                    checked: frame.nrLayer.fineTune?.enabled ?? false
                                                    onToggled: on => frame.editLayer("fine.enabled", on ? 1 : 0)
                                                }
                                            }
                                            // Compact preview chips when off so the card feels purposeful instead of empty.
                                            Flow {
                                                visible: !(frame.nrLayer.fineTune?.enabled ?? false)
                                                Layout.fillWidth: true
                                                spacing: 6
                                                Repeater {
                                                    model: [qsTr("暗/中/高三区响应"), qsTr("大面光影 · 微反差 · 精细纹理"), qsTr("暗边/亮边光晕收敛"), qsTr("提亮/压暗/色度安全上限")]
                                                    delegate: VTag { required property string modelData; text: modelData }
                                                }
                                            }
                                            Repeater {
                                                model: (frame.nrLayer.fineTune?.enabled ?? false) ? [
                                                    {key:"shadows",label:qsTr("暗部区域响应"),min:0,max:4,defaultValue:1},
                                                    {key:"midtones",label:qsTr("中间调立体感"),min:0,max:4,defaultValue:1},
                                                    {key:"highlights",label:qsTr("高光区域响应"),min:0,max:4,defaultValue:1},
                                                    {key:"tone",label:qsTr("大面体块光影"),min:0,max:4,defaultValue:1},
                                                    {key:"clarity",label:qsTr("局部微反差"),min:0,max:4,defaultValue:1},
                                                    {key:"texture",label:qsTr("精细材质纹理"),min:0,max:4,defaultValue:1},
                                                    {key:"radius",label:qsTr("空间分离半径"),min:1,max:4,defaultValue:2},
                                                    {key:"hue",label:qsTr("色相鲜活度"),min:0,max:4,defaultValue:1},
                                                    {key:"darkHalo",label:qsTr("暗边光晕收敛"),min:0,max:1,defaultValue:0},
                                                    {key:"brightHalo",label:qsTr("亮边光晕收敛"),min:0,max:1,defaultValue:0},
                                                    {key:"maxBrighten",label:qsTr("提亮安全上限（档）"),hint:qsTr("设为 0 不限制"),min:0,max:4,defaultValue:0},
                                                    {key:"maxDarken",label:qsTr("压暗安全上限（档）"),hint:qsTr("设为 0 不限制"),min:0,max:4,defaultValue:0},
                                                    {key:"maxChroma",label:qsTr("色度安全上限"),hint:qsTr("设为 0 不限制"),min:0,max:2,defaultValue:0}
                                                ] : []
                                                delegate: StudioSliderRow {
                                                    required property var modelData
                                                    spec: modelData
                                                    amount: frame.nrLayer.fineTune?.[modelData.key] ?? modelData.defaultValue
                                                    onEdited: v => frame.editLayer("fine." + modelData.key, v)
                                                }
                                            }
                                            VButton {
                                                visible: frame.nrLayer.fineTune?.enabled ?? false
                                                text: qsTr("重置全部 13 项分频微调")
                                                ghost: true
                                                onClicked: frame.editLayer("fine.reset", 1)
                                            }
                                        }
                                    }
                                }
                            }

                            // =========================================================================
                            // WORKSPACE 3: 护栏与抗闪 (9-Param Anti-Distortion + Temporal Anti-Flicker)
                            // =========================================================================
                            Flickable {
                                anchors.fill: parent
                                visible: win.activeSection === "guard"
                                contentWidth: width
                                contentHeight: guardGrid.implicitHeight + 32
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: VScrollBar {}

                                GridLayout {
                                    id: guardGrid
                                    x: 16; y: 16
                                    width: parent.width - 32
                                    columns: parent.width >= 760 ? 2 : 1
                                    columnSpacing: 14
                                    rowSpacing: 12

                                    // Left: Anti-Distortion Guardrails
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignTop
                                        spacing: 12

                                        StudioSectionCard {
                                            title: qsTr("画质防失真护栏")
                                            subtitle: frame.residualStack ? qsTr("残差层直接继承上游护栏") : qsTr("约束偏色、过曝、死黑与闪烁")
                                            Text {
                                                visible: frame.residualStack
                                                Layout.fillWidth: true
                                                wrapMode: Text.WordWrap
                                                text: qsTr("低成本残差层复用上游真实 NR 层的变化量，防失真护栏请在对应的上游真实 NR 层中调节。")
                                                color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12
                                            }
                                            VRow {
                                                visible: !frame.residualStack
                                                label: qsTr("开启防失真护栏")
                                                hint: qsTr("防止 AI 改过头（人物偏色、天空过曝、暗部死黑）；满意原效果可保持关闭")
                                                VSwitch {
                                                    checked: frame.nrLayer.correctionEnabled ?? false
                                                    onToggled: on => frame.editLayer("correctionEnabled", on ? 1 : 0)
                                                }
                                            }
                                            Flow {
                                                visible: !frame.residualStack && !(frame.nrLayer.correctionEnabled ?? false)
                                                Layout.fillWidth: true
                                                spacing: 6
                                                Repeater {
                                                    model: [qsTr("色相/色度防偏色"), qsTr("高光防过曝 · 暗部防死黑"), qsTr("智能自动 / 9 项手动蛛网图"), qsTr("时域闪烁协同稳流")]
                                                    delegate: VTag { required property string modelData; text: modelData }
                                                }
                                            }
                                            VRow {
                                                visible: !frame.residualStack && (frame.nrLayer.correctionEnabled ?? false)
                                                label: qsTr("护栏模式")
                                                VSeg {
                                                    options: [{ id: "1", label: qsTr("智能自动") }, { id: "0", label: qsTr("手动精调") }]
                                                    current: (frame.nrLayer.correctionAuto ?? true) ? "1" : "0"
                                                    onPicked: id => frame.editLayer("correctionAuto", Number(id))
                                                }
                                            }
                                            StudioSliderRow {
                                                visible: !frame.residualStack && (frame.nrLayer.correctionEnabled ?? false) && (frame.nrLayer.correctionAuto ?? true)
                                                spec: ({ key: "correctionAmount", label: qsTr("智能护栏力度"), hint: qsTr("0 保留原始变化，1 按当前风格完整纠偏"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.correctionAmount ?? 1
                                                onEdited: v => frame.editLayer("correctionAmount", v)
                                            }
                                            VRow {
                                                visible: !frame.residualStack && (frame.nrLayer.correctionEnabled ?? false) && !(frame.nrLayer.correctionAuto ?? true)
                                                label: qsTr("手动视图")
                                                VSeg {
                                                    options: [{ id: "list", label: qsTr("滑条列表") }, { id: "web", label: qsTr("蛛网图") }]
                                                    current: frame.correctionWeb ? "web" : "list"
                                                    onPicked: id => veyra.setPreference("nrCorrectionView", id)
                                                }
                                            }
                                            NrWebPad {
                                                Layout.fillWidth: true
                                                visible: !frame.residualStack && (frame.nrLayer.correctionEnabled ?? false) && !(frame.nrLayer.correctionAuto ?? true) && frame.correctionWeb
                                                identity: "studio-corr:" + frame.nrLayer.index + ":" + frame.nrLayer.runtime
                                                axes: frame.correctionSpecs
                                                values: frame.nrLayer
                                                onEdited: (k, v) => frame.editLayer(k, v)
                                            }
                                            Repeater {
                                                model: (!frame.residualStack && (frame.nrLayer.correctionEnabled ?? false) && !(frame.nrLayer.correctionAuto ?? true) && !frame.correctionWeb)
                                                       ? frame.correctionSpecs : []
                                                delegate: StudioSliderRow {
                                                    required property var modelData
                                                    spec: modelData
                                                    amount: frame.nrLayer[modelData.key] ?? modelData.defaultValue
                                                    onEdited: v => frame.editLayer(modelData.key, v)
                                                }
                                            }
                                            VButton {
                                                visible: !frame.residualStack && (frame.nrLayer.correctionEnabled ?? false) && !(frame.nrLayer.correctionAuto ?? true)
                                                text: qsTr("载入当前风格的推荐护栏值")
                                                ghost: true
                                                onClicked: frame.editLayer("correctionUseAuto", 1)
                                            }
                                        }
                                    }

                                    // Right: Temporal Anti-Flicker
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignTop
                                        spacing: 12

                                        StudioSectionCard {
                                            visible: !frame.residualStack
                                            title: qsTr("时域防画面闪烁")
                                            subtitle: qsTr("需配合光流 · 稳定树叶、栅栏与细小文字")
                                            VRow {
                                                label: qsTr("开启防画面闪烁")
                                                hint: (frame.nrLayer.correctionEnabled ?? false)
                                                      ? qsTr("防失真护栏已开启，时域抗闪已由护栏自动接管")
                                                      : qsTr("减轻复杂纹理与字幕边缘的细微帧间闪烁（需光流）")
                                                VSwitch {
                                                    checked: frame.nrLayer.temporal ?? false
                                                    enabled: !(frame.nrLayer.correctionEnabled ?? false)
                                                    onToggled: on => frame.editLayer("temporal", on ? 1 : 0)
                                                }
                                            }
                                            VRow {
                                                visible: frame.nrLayer.temporal ?? false
                                                label: qsTr("防闪烁策略")
                                                hint: qsTr("智能跟随适合绝大多数场景；文字/静态画面选静止优先，怕变糊选保留纹理")
                                                VSelect {
                                                    enabled: !(frame.nrLayer.correctionEnabled ?? false)
                                                    options: [
                                                        {id:"1",label:qsTr("静止优先（文字更稳）")},
                                                        {id:"2",label:qsTr("智能跟随（默认）")},
                                                        {id:"3",label:qsTr("智能增强（抗闪更强）")},
                                                        {id:"4",label:qsTr("保留纹理（不易变糊）")}
                                                    ]
                                                    value: options.find(o => Number(o.id) === frame.nrLayer.antiFlicker)?.label ?? qsTr("智能跟随（默认）")
                                                    onPicked: id => frame.editLayer("antiFlicker", Number(id))
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // =========================================================================
                            // WORKSPACE 4: 神经引擎调谐 (Veyra Original 5-Band Depth EQ + 12 High-Impact Controls)
                            // =========================================================================
                            Flickable {
                                anchors.fill: parent
                                visible: win.activeSection === "neural"
                                contentWidth: width
                                contentHeight: neuralCol.implicitHeight + 32
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: VScrollBar {}

                                ColumnLayout {
                                    id: neuralCol
                                    x: 16; y: 16
                                    width: parent.width - 32
                                    spacing: 12

                                    // Unavailable message (AMD NR or Residual Stack)
                                    StudioSectionCard {
                                        visible: frame.residualStack || frame.labModel <= 0
                                        title: qsTr("神经引擎调谐暂不可用")
                                        Text {
                                            Layout.fillWidth: true
                                            wrapMode: Text.WordWrap
                                            color: Theme.t2
                                            font.family: Theme.fontUi
                                            font.pixelSize: 12
                                            text: frame.residualStack
                                                  ? qsTr("低成本残差层不执行独立神经网络推理，请切换到对应的真实 NR 层进行神经引擎调谐。")
                                                  : qsTr("当前 NR 版本不支持神经权重调谐。请在「管线与运行」中选择 RTX 20–50 · SF 310.9.16（模型 A 或模型 B）即可开启。")
                                        }
                                    }

                                    // Active Veyra Original Neural Engine Sculpting Workspace
                                    ColumnLayout {
                                        visible: !frame.residualStack && frame.labModel > 0
                                        Layout.fillWidth: true
                                        spacing: 12

                                        // Top Control Strip + Veyra 4 One-Click Presets
                                        Rectangle {
                                            Layout.fillWidth: true
                                            implicitHeight: neuralTopCol.implicitHeight + 22
                                            radius: Theme.rCard
                                            color: Theme.card
                                            border.width: 1
                                            border.color: Theme.stroke
                                            ColumnLayout {
                                                id: neuralTopCol
                                                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                                                anchors.margins: 11
                                                spacing: 10

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 10
                                                    VSwitch {
                                                        objectName: "nr-studio-neural-enabled"
                                                        checked: frame.nrLayer.labEnabled ?? false
                                                        onToggled: on => veyra.setNrModelLabEnabled(frame.nrLayer.index, frame.labModel, on)
                                                    }
                                                    ColumnLayout {
                                                        spacing: 1
                                                        Text {
                                                            text: qsTr("启用神经引擎调谐 · 模型 %1（同型号 NR 层共享）").arg(frame.labModel === 1 ? qsTr("A · 高精度") : qsTr("B · 性能优先"))
                                                            color: Theme.t1
                                                            font.family: Theme.fontUi
                                                            font.pixelSize: Theme.fsBody
                                                            font.weight: Font.DemiBold
                                                        }
                                                        Text {
                                                            text: frame.labStatus.length > 0 ? frame.labStatus : qsTr("基于实测筛选的 12 项核心主轴 + 5 段深度均衡器，拖动实时热更新，松手保存")
                                                            color: Theme.t3
                                                            font.family: Theme.fontUi
                                                            font.pixelSize: 11
                                                            elide: Text.ElideRight
                                                            Layout.fillWidth: true
                                                        }
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                    VButton {
                                                        text: qsTr("撤销")
                                                        fontSize: Theme.fsSmall; implicitHeight: 26
                                                        enabled: frame.nrLayer.labCanUndo ?? false
                                                        onClicked: veyra.undoNrModelLab(frame.nrLayer.index, frame.labModel)
                                                    }
                                                    VButton {
                                                        text: qsTr("复制方案")
                                                        fontSize: Theme.fsSmall; implicitHeight: 26
                                                        onClicked: veyra.copyNrModelLabRecipe(frame.nrLayer.index, frame.labModel)
                                                    }
                                                    VButton {
                                                        text: qsTr("粘贴方案")
                                                        fontSize: Theme.fsSmall; implicitHeight: 26
                                                        onClicked: veyra.pasteNrModelLabRecipe(frame.nrLayer.index, frame.labModel, 0)
                                                    }
                                                    VButton {
                                                        text: qsTr("全部归零")
                                                        fontSize: Theme.fsSmall; implicitHeight: 26
                                                        onClicked: veyra.resetNrModelLab(frame.nrLayer.index, frame.labModel, -1)
                                                    }
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 6
                                                    Text { text: qsTr("Veyra 调谐预设"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11 }
                                                    Repeater {
                                                        model: [
                                                            { id: "default", label: qsTr("原厂均衡") },
                                                            { id: "cinema",  label: qsTr("影院深邃") },
                                                            { id: "crisp",   label: qsTr("锐利写实") },
                                                            { id: "vivid",   label: qsTr("通透鲜活") }
                                                        ]
                                                        delegate: VButton {
                                                            required property var modelData
                                                            text: modelData.label
                                                            fontSize: Theme.fsSmall
                                                            implicitHeight: 26
                                                            onClicked: frame.applyNeuralPreset(modelData.id)
                                                        }
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                    // Paused-frame A/B quick switcher
                                                    Row {
                                                        visible: veyra.hasSource && !veyra.isCapture && (veyra.paused || veyra.isImage)
                                                        spacing: 4
                                                        VButton { text: qsTr("原画"); fontSize: Theme.fsSmall; implicitHeight: 26; ghost: veyra.nrLabPreviewMode !== 3; onClicked: veyra.setNrLabPreviewMode(3, frame.nrLayer.index, frame.labModel) }
                                                        VButton { text: qsTr("当前调谐"); fontSize: Theme.fsSmall; implicitHeight: 26; ghost: veyra.nrLabPreviewMode !== 0; onClicked: veyra.setNrLabPreviewMode(0, frame.nrLayer.index, frame.labModel) }
                                                        VButton { text: qsTr("上次调谐"); fontSize: Theme.fsSmall; implicitHeight: 26; ghost: veyra.nrLabPreviewMode !== 2; enabled: frame.nrLayer.labCanUndo ?? false; onClicked: veyra.setNrLabPreviewMode(2, frame.nrLayer.index, frame.labModel) }
                                                    }
                                                }
                                            }
                                        }

                                        // Hero: 5-Band Neural Depth Equalizer (subtly softened while off, auto-enables on drag)
                                        NrDepthEq {
                                            objectName: "nr-studio-depth-eq"
                                            Layout.fillWidth: true
                                            opacity: (frame.nrLayer.labEnabled ?? false) ? 1.0 : 0.78
                                            Behavior on opacity { NumberAnimation { duration: Theme.d(180) } }
                                            bands: frame.eqBandsSpec
                                            values: frame.eqBandValues
                                            enabledControl: frame.hasLayer && frame.labModel > 0
                                            onBandLiveChanged: (bandKey, val) => frame.commitNeuralBand(bandKey, val, true)
                                            onBandCommitted: (bandKey, val) => frame.commitNeuralBand(bandKey, val, false)
                                            onResetAll: veyra.resetNrModelLab(frame.nrLayer.index, frame.labModel, 4)
                                        }

                                        // 12 High-Impact Veyra Original Core Controls in 3 Clean Cards
                                        GridLayout {
                                            Layout.fillWidth: true
                                            opacity: (frame.nrLayer.labEnabled ?? false) ? 1.0 : 0.78
                                            Behavior on opacity { NumberAnimation { duration: Theme.d(180) } }
                                            columns: neuralCol.width >= 760 ? 2 : 1
                                            columnSpacing: 14
                                            rowSpacing: 12

                                            StudioSectionCard {
                                                Layout.alignment: Qt.AlignTop
                                                title: qsTr("神经主干驱动（3 项）")
                                                subtitle: qsTr("高影响力全局语义与重绘比例")
                                                Repeater {
                                                    model: frame.neuralBackboneSpecs
                                                    delegate: StudioSliderRow {
                                                        required property var modelData
                                                        objectName: "nr-studio-neural-" + modelData.key
                                                        spec: modelData
                                                        amount: Neural.readControlValue(modelData.spec, frame.labAxisMap)
                                                        live: true
                                                        liveInterval: 110
                                                        decimals: 2
                                                        onEdited: v => frame.commitNeuralControl(modelData.spec, v, dragging)
                                                    }
                                                }
                                            }

                                            StudioSectionCard {
                                                Layout.alignment: Qt.AlignTop
                                                title: qsTr("结构、时域与噪点基因（4 项）")
                                                subtitle: qsTr("原图纹理透传、时域稳定与颗粒感")
                                                Repeater {
                                                    model: frame.neuralStructureSpecs
                                                    delegate: StudioSliderRow {
                                                        required property var modelData
                                                        objectName: "nr-studio-neural-" + modelData.key
                                                        spec: modelData
                                                        amount: Neural.readControlValue(modelData.spec, frame.labAxisMap)
                                                        live: true
                                                        liveInterval: 110
                                                        decimals: 2
                                                        onEdited: v => frame.commitNeuralControl(modelData.spec, v, dragging)
                                                    }
                                                }
                                            }

                                            StudioSectionCard {
                                                Layout.columnSpan: neuralCol.width >= 760 ? 2 : 1
                                                title: qsTr("影调与色彩基因（5 项）")
                                                subtitle: qsTr("神经网络内部光影基底与色彩风格倾向")
                                                GridLayout {
                                                    Layout.fillWidth: true
                                                    columns: neuralCol.width >= 760 ? 2 : 1
                                                    columnSpacing: 18
                                                    rowSpacing: 6
                                                    Repeater {
                                                        model: frame.neuralToneSpecs
                                                        delegate: StudioSliderRow {
                                                            required property var modelData
                                                            objectName: "nr-studio-neural-" + modelData.key
                                                            spec: modelData
                                                            amount: Neural.readControlValue(modelData.spec, frame.labAxisMap)
                                                            live: true
                                                            liveInterval: 110
                                                            decimals: 2
                                                            onEdited: v => frame.commitNeuralControl(modelData.spec, v, dragging)
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // =========================================================================
                            // WORKSPACE 5: 管线与运行 (Backend, Model A/B, Resolution, Motion, Order, Layer Actions)
                            // =========================================================================
                            Flickable {
                                anchors.fill: parent
                                visible: win.activeSection === "pipeline"
                                contentWidth: width
                                contentHeight: pipeGrid.implicitHeight + 32
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: VScrollBar {}

                                GridLayout {
                                    id: pipeGrid
                                    x: 16; y: 16
                                    width: parent.width - 32
                                    columns: parent.width >= 760 ? 2 : 1
                                    columnSpacing: 14
                                    rowSpacing: 12

                                    // Left: Runtime, Performance Model, Residual Stack, Internal Resolution
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignTop
                                        spacing: 12

                                        StudioSectionCard {
                                            title: qsTr("推理引擎与内部分辨率")
                                            subtitle: qsTr("切换引擎或分辨率会重建 NR 管线")
                                            VRow {
                                                visible: frame.residualStack || (frame.nrLayer.stackAvailable ?? false)
                                                label: qsTr("低成本残差层")
                                                hint: frame.residualStack && !(frame.nrLayer.stackHasBase ?? false)
                                                      ? qsTr("当前旁路。请将此层放到真实 NR 层之后。")
                                                      : qsTr("复用连续 NR 段的画面变化，省去这一层的模型推理")
                                                VSwitch {
                                                    checked: frame.residualStack
                                                    onToggled: on => frame.editLayer("residualStack", on ? 1 : 0)
                                                }
                                            }
                                            VRow {
                                                visible: !frame.residualStack
                                                label: qsTr("NR 版本")
                                                hint: qsTr("全链共享 · 切换会重建 NR 管线")
                                                VSelect {
                                                    implicitWidth: 204
                                                    value: frame.nrLayer.runtime === 4 ? frame.amdRuntimeLabel
                                                           : frame.nrLayer.runtime === 3 ? qsTr("RTX 50 · NVIDIA 原版")
                                                           : "RTX 20–50 · SF 310.9.16"
                                                    options: veyra.nrRuntimeChoices || [
                                                        {id:"2",label:"RTX 20–50 · SF 310.9.16"},
                                                        {id:"3",label:qsTr("RTX 50 · NVIDIA 原版")},
                                                        {id:"4",label:qsTr("RX 7000 / 9000 · AMD NR（实验）")}
                                                    ]
                                                    onPicked: id => frame.editLayer("runtime", Number(id))
                                                }
                                            }
                                            VRow {
                                                visible: !frame.residualStack
                                                label: qsTr("性能优先模型（Model B）")
                                                hint: frame.amdNr ? qsTr("开启使用轻量 Small 模型，关闭使用原版高精度模型")
                                                                  : qsTr("开启使用轻量 Model B（省 25–40% 耗时）；关闭使用高精度 Model A")
                                                enabled: (frame.nrLayer.runtime === 2 || frame.amdNr) && frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                VSwitch {
                                                    checked: frame.nrLayer.performance ?? true
                                                    onToggled: on => frame.editLayer("performance", on ? 1 : 0)
                                                }
                                            }
                                            VRow {
                                                visible: !frame.residualStack
                                                label: qsTr("内部处理分辨率")
                                                hint: qsTr("内部降采样 · 不改变最终输出尺寸")
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                VSelect {
                                                    value: frame.manualSize ? qsTr("手动")
                                                           : (frame.sizeChoices.find(o => Number(o.id) === frame.nrLayer.sizePolicy)?.label ?? qsTr("未知"))
                                                    options: frame.sizeChoices
                                                    onPicked: id => id === "manual"
                                                                    ? frame.editLayer("sizePercent", frame.lastManualPercent)
                                                                    : frame.editLayer("sizePolicy", Number(id))
                                                }
                                            }
                                            VRow {
                                                visible: !frame.residualStack && frame.manualSize
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                label: qsTr("手动处理比例")
                                                hint: qsTr("松开后应用 · 宽高同比例缩放")
                                                value: Math.round(studioPercentSlider.displayedValue) + "%"
                                                VSlider {
                                                    id: studioPercentSlider
                                                    valueFromModel: true
                                                    resettable: true; defaultValue: 100
                                                    implicitWidth: 146
                                                    from: 25; to: 100; stepSize: 1
                                                    live: false
                                                    value: frame.nrLayer.sizePercent ?? 100
                                                    onMoved: v => frame.editLayer("sizePercent", Math.round(v))
                                                }
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                visible: !frame.residualStack && frame.nrLayer.sizePolicy === 6
                                                wrapMode: Text.WordWrap
                                                color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
                                                text: qsTr("自动档按显卡负载动态调整 100%–40%；预建实例约增加 1.7 GB 显存。") +
                                                      (veyra.nrAutoStatus.length > 0 ? "\n" + veyra.nrAutoStatus : "")
                                            }
                                        }
                                    }

                                    // Right: Motion Source, NVOF Grid, Pipeline Order & Layer Management
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignTop
                                        spacing: 12

                                        StudioSectionCard {
                                            visible: !frame.residualStack
                                            title: qsTr("运动估计与管线顺序")
                                            VRow {
                                                label: qsTr("NR 运动来源")
                                                hint: qsTr("全链共享；抗闪烁开启时仍需估算光流")
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                VSeg {
                                                    options: [{ id: "0", label: qsTr("零运动") }, { id: "1", label: qsTr("光流") }]
                                                    current: String(veyra.nrMotionSource)
                                                    onPicked: id => veyra.nrMotionSource = Number(id)
                                                }
                                            }
                                            VRow {
                                                visible: !veyra.isImage && veyra.nrUsesOpticalFlow
                                                         && veyra.opticalFlowChoice === 0 && Support.available(veyra, "flow0")
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                label: qsTr("NVIDIA 光流网格")
                                                hint: qsTr("全链共享 · 切换会重建光流资源")
                                                value: veyra.activeNvidiaFlowGrid > 0
                                                       ? qsTr("实际网格 %1×%2").arg(veyra.activeNvidiaFlowGrid).arg(veyra.activeNvidiaFlowGrid) : ""
                                                VSeg {
                                                    options: [{ id: "4", label: "4×4" }, { id: "2", label: "2×2" }, { id: "1", label: "1×1" }]
                                                    current: String(veyra.nvidiaFlowGrid)
                                                    onPicked: id => veyra.nvidiaFlowGrid = Number(id)
                                                }
                                            }
                                            VRow {
                                                label: qsTr("先画质增强再放大（更省显卡）")
                                                hint: qsTr("把 NR 移到超分前处理（更低延迟、省显卡）；看电影追求极致细节可关")
                                                VSwitch {
                                                    checked: veyra.lowLatency
                                                    onToggled: on => veyra.lowLatency = on
                                                }
                                            }
                                        }

                                        StudioSectionCard {
                                            title: qsTr("图层管理")
                                            Flow {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                VButton {
                                                    iconName: "copy"
                                                    text: qsTr("复制此层")
                                                    enabled: win.allLayers.length < 4
                                                    onClicked: {
                                                        const nextIdx = veyra.duplicateNrLayer(frame.nrLayer.index)
                                                        if (nextIdx >= 0) win.targetNodeIndex = nextIdx
                                                    }
                                                }
                                                VButton {
                                                    iconName: "reset"
                                                    text: qsTr("恢复此层默认")
                                                    onClicked: veyra.resetNrLayer(frame.nrLayer.index)
                                                }
                                                VButton {
                                                    iconName: "trash"
                                                    text: qsTr("删除此层")
                                                    danger: true
                                                    onClicked: veyra.removeEffect(frame.nrLayer.index)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    }
                }

                // ---- Native 8-Edge & 4-Corner Frameless Resize Handles ----
                MouseArea { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 5; cursorShape: Qt.SizeVerCursor; onPressed: win.startSystemResize(Qt.TopEdge) }
                MouseArea { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 6; cursorShape: Qt.SizeVerCursor; onPressed: win.startSystemResize(Qt.BottomEdge) }
                MouseArea { anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 6; cursorShape: Qt.SizeHorCursor; onPressed: win.startSystemResize(Qt.LeftEdge) }
                MouseArea { anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 6; cursorShape: Qt.SizeHorCursor; onPressed: win.startSystemResize(Qt.RightEdge) }
                MouseArea { anchors.left: parent.left; anchors.top: parent.top; width: 10; height: 10; cursorShape: Qt.SizeFDiagCursor; onPressed: win.startSystemResize(Qt.TopEdge | Qt.LeftEdge) }
                MouseArea { anchors.right: parent.right; anchors.top: parent.top; width: 10; height: 10; cursorShape: Qt.SizeBDiagCursor; onPressed: win.startSystemResize(Qt.TopEdge | Qt.RightEdge) }
                MouseArea { anchors.left: parent.left; anchors.bottom: parent.bottom; width: 12; height: 12; cursorShape: Qt.SizeBDiagCursor; onPressed: win.startSystemResize(Qt.BottomEdge | Qt.LeftEdge) }
                MouseArea { anchors.right: parent.right; anchors.bottom: parent.bottom; width: 12; height: 12; cursorShape: Qt.SizeFDiagCursor; onPressed: win.startSystemResize(Qt.BottomEdge | Qt.RightEdge) }
            }
        }
    }
}
