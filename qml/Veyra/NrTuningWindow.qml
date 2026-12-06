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
    Timer {
        id: sizeSaveTimer
        interval: 400
        onTriggered: if (win.visible) win.sizeSaved(Math.round(win.width), Math.round(win.height))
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
                    return choice ? choice.label : qsTr("RX 7000 / 9000 · AMD NR (experimental)")
                }

                readonly property var sizeChoices: [
                    {id:"2",label:"480p"}, {id:"3",label:"720p"}, {id:"4",label:"900p"},
                    {id:"0",label:qsTr("1080p · default")},
                    {id:"5",label:"1440p",disabled:amdNr,note:amdNr ? qsTr("AMD NR has a maximum 1080p pixel budget") : ""},
                    {id:"1",label:qsTr("Native"),disabled:amdNr,note:amdNr ? qsTr("AMD NR has a maximum 1080p pixel budget") : ""},
                    {id:"6",label:qsTr("Auto (by load)"),disabled:autoReason.length > 0,note:autoReason},
                    {id:"manual",label:qsTr("Manual")}
                ]
                readonly property string sizeLabel: !hasLayer ? ""
                    : manualSize ? (qsTr("Manual · %1%").arg(nrLayer.sizePercent ?? 100))
                    : (sizeChoices.find(o => Number(o.id) === nrLayer.sizePolicy)?.label ?? qsTr("Unknown"))

                function usesWeb(key) {
                    const prefs = veyra.preferences
                    return (prefs[key] ?? (prefs.nrWebEditor === true ? "web" : "list")) === "web"
                }
                readonly property bool residualWeb: usesWeb("nrResidualView")
                readonly property bool correctionWeb: usesWeb("nrCorrectionView")

                readonly property var inferenceResidualSpecs: [
                    {key:"total",label:qsTr("Overall Enhancement Strength"),hint:qsTr("Overall multiplier (max 5.00); default 1.00"),min:0,max:5,defaultValue:1},
                    {key:"darken",label:qsTr("Shadow Depth"),hint:qsTr("Control how much AI deepens dark regions"),min:0,max:3.5,defaultValue:1},
                    {key:"brighten",label:qsTr("Highlight Boost"),hint:qsTr("Control how much AI lifts highlights and detail"),min:0,max:3.5,defaultValue:1},
                    {key:"color",label:qsTr("Color Vibrance"),hint:qsTr("Control how much AI boosts color saturation"),min:0,max:3.5,defaultValue:1},
                    {key:"luminance",label:qsTr("Contrast Depth"),hint:qsTr("Control how much AI enhances tonal depth"),min:0,max:3.5,defaultValue:1}
                ]
                readonly property var residualSpecs: residualStack ? [
                    {key:"stackStrength",label:qsTr("Stack strength"),hint:qsTr("0 bypasses this layer, 1 applies the full effect"),min:0,max:1,defaultValue:1},
                    inferenceResidualSpecs[1], inferenceResidualSpecs[2], inferenceResidualSpecs[3],
                    {key:"stackLimit",label:qsTr("Change limit"),hint:qsTr("Tame overly strong brightness and color shifts"),min:0,max:1,defaultValue:0},
                    {key:"stackDetail",label:qsTr("Detail emphasis"),hint:qsTr("Prioritize stacking edges and fine textures"),min:0,max:1,defaultValue:0}
                ] : inferenceResidualSpecs

                readonly property var correctionSpecs: [
                    {key:"hueProtection",label:qsTr("Anti-Color-Shift (Hue Guard)"),hint:qsTr("Prevents skin tones or objects from shifting yellow/red; keeps original hue"),min:0,max:1,defaultValue:1},
                    {key:"chromaProtection",label:qsTr("Anti-Oversaturation (Chroma Guard)"),hint:qsTr("Caps excessive saturation while preserving natural enhancement"),min:0,max:1,defaultValue:0.75},
                    {key:"neutralProtection",label:qsTr("Neutral White Guard"),hint:qsTr("Prevent color casts on white walls, clouds, and neutral grays"),min:0,max:1,defaultValue:0},
                    {key:"colorRetention",label:qsTr("Source color retention"),hint:qsTr("1.00 preserves original hue and saturation completely"),min:0,max:1,defaultValue:0},
                    {key:"luminanceRetention",label:qsTr("Preserve Source Brightness"),hint:qsTr("1.00 preserves original luminance completely"),min:0,max:1,defaultValue:0},
                    {key:"shadowProtection",label:qsTr("Shadow Detail Guard"),hint:qsTr("Prevent crushed blacks and retain shadow detail"),min:0,max:1,defaultValue:0},
                    {key:"highlightProtection",label:qsTr("Anti-Clipping (Highlight Guard)"),hint:qsTr("Prevents skies and lights from blowing out"),min:0,max:1,defaultValue:1},
                    {key:"localCompression",label:qsTr("Local Contrast Smoothing"),hint:qsTr("Soften abrupt local brightness and color jumps"),min:0,max:1,defaultValue:0.75},
                    {key:"temporalStability",label:qsTr("Temporal Anti-Flicker"),hint:qsTr("Reduces fine shimmer during playback; not visible on a paused frame"),min:0,max:1,defaultValue:0.8}
                ]

                function editLayer(key, value) {
                    if (!nrLayer) return
                    veyra.setNrLayerParameter(nrLayer.index, key, value)
                }

                // ---- Upgraded 4-Plane + Z-Wheel 2D Texture Sculpt Pad state ----
                property string padPlane: "sculpt" // sculpt | contrast | chroma | fine
                readonly property var padPlanes: residualStack ? [
                    {
                        id: "contrast", label: qsTr("Shadow × Highlight"),
                        xKey: "darken", xLabel: qsTr("Shadow Contrast"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "brighten", yLabel: qsTr("Highlight Lift"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "stackStrength", zLabel: qsTr("Stack strength"), zMin: 0, zMax: 1.0, zStep: 0.05, zDef: 1.0,
                        bl: qsTr("Soft / Low Contrast"), tr: qsTr("Deep Shadows / Crisp Highlights")
                    },
                    {
                        id: "chroma", label: qsTr("Color × Detail"),
                        xKey: "color", xLabel: qsTr("Color Boost"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "stackDetail", yLabel: qsTr("Detail emphasis"), yMin: 0, yMax: 1.0, yDef: 0.0,
                        zKey: "stackLimit", zLabel: qsTr("Change limit"), zMin: 0, zMax: 1.0, zStep: 0.05, zDef: 0.0,
                        bl: qsTr("Natural / Soft"), tr: qsTr("Vivid Color / Crisp Edges")
                    }
                ] : (amdNr ? [
                    {
                        id: "contrast", label: qsTr("Shadow × Highlight"),
                        xKey: "darken", xLabel: qsTr("Shadow Contrast"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "brighten", yLabel: qsTr("Highlight Lift"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "total", zLabel: qsTr("Overall Enhancement Strength"), zMin: 0, zMax: 5.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("Gentle Roll-off"), tr: qsTr("Deep Shadows / Bright Highlights")
                    },
                    {
                        id: "chroma", label: qsTr("Color × Depth"),
                        xKey: "color", xLabel: qsTr("Color Boost"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "luminance", yLabel: qsTr("Luminance Depth"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "intensity", zLabel: qsTr("AI Model Strength"), zMin: 0, zMax: 1.0, zStep: 0.05, zDef: 1.0,
                        bl: qsTr("Calm / Smooth"), tr: qsTr("Rich Color / 3D Depth")
                    },
                    {
                        id: "fine", label: qsTr("Tone × Texture"),
                        xKey: "fine.tone", xLabel: qsTr("Broad Tone"), xMin: 0, xMax: 4.0, xDef: 1.0,
                        yKey: "fine.texture", yLabel: qsTr("Fine Texture"), yMin: 0, yMax: 4.0, yDef: 1.0,
                        zKey: "fine.clarity", zLabel: qsTr("Local Micro-Contrast"), zMin: 0, zMax: 4.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("Smooth / Calm"), tr: qsTr("3D Volume / Crisp Texture")
                    }
                ] : [
                    {
                        id: "sculpt", label: qsTr("Structure × Tone"),
                        xKey: "structure", xLabel: qsTr("Local structure"), xMin: 0, xMax: 1.0, xDef: 1.0,
                        yKey: "tone", yLabel: qsTr("Local tone"), yMin: 0, yMax: 1.0, yDef: 1.0,
                        zKey: "total", zLabel: qsTr("Overall Enhancement Strength"), zMin: 0, zMax: 5.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("Soft / Light Tone"), tr: qsTr("Crisp Structure / Strong Tone")
                    },
                    {
                        id: "contrast", label: qsTr("Shadow × Highlight"),
                        xKey: "darken", xLabel: qsTr("Shadow Contrast"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "brighten", yLabel: qsTr("Highlight Lift"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "total", zLabel: qsTr("Overall Enhancement Strength"), zMin: 0, zMax: 5.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("Gentle Roll-off"), tr: qsTr("Deep Shadows / Crisp Highlights")
                    },
                    {
                        id: "chroma", label: qsTr("Color × Depth"),
                        xKey: "color", xLabel: qsTr("Color Boost"), xMin: 0, xMax: 3.5, xDef: 1.0,
                        yKey: "luminance", yLabel: qsTr("Luminance Depth"), yMin: 0, yMax: 3.5, yDef: 1.0,
                        zKey: "intensity", zLabel: qsTr("AI Model Strength"), zMin: 0, zMax: 1.0, zStep: 0.05, zDef: 1.0,
                        bl: qsTr("Calm / Smooth"), tr: qsTr("Rich Color / 3D Depth")
                    },
                    {
                        id: "fine", label: qsTr("Tone × Texture"),
                        xKey: "fine.tone", xLabel: qsTr("Broad Tone"), xMin: 0, xMax: 4.0, xDef: 1.0,
                        yKey: "fine.texture", yLabel: qsTr("Fine Texture"), yMin: 0, yMax: 4.0, yDef: 1.0,
                        zKey: "fine.clarity", zLabel: qsTr("Local Micro-Contrast"), zMin: 0, zMax: 4.0, zStep: 0.1, zDef: 1.0,
                        bl: qsTr("Smooth / Calm"), tr: qsTr("3D Volume / Crisp Texture")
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
                        shallow: { title: qsTr("Shallow Relief"), sub: qsTr("Surface sharpness & edges") },
                        mid:     { title: qsTr("Mid Volume"),   sub: qsTr("Material transitions & volume") },
                        context: { title: qsTr("Global Context"),   sub: qsTr("Scene context & cohesion") },
                        deep:    { title: qsTr("Deep Lighting"),   sub: qsTr("Broad tonal rebuild") },
                        crisp:   { title: qsTr("Final Crispness"),   sub: qsTr("Final frame crispness") }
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
                    semantic:        { label: qsTr("Global Semantic Weight"), hint: qsTr("Drives global scene semantics and material reconstruction (strongest primary axis)") },
                    tension:         { label: qsTr("Feature Tension"), hint: qsTr("Boosts nonlinear micro-detail and visual depth punch") },
                    sourceAnchor:    { label: qsTr("Source Anchor Blend"), hint: qsTr("Higher stays faithful to original game textures; lower leans toward AI re-synthesis") },
                    baseLighting:    { label: qsTr("Base Lighting Depth"), hint: qsTr("Adjusts full-resolution base lighting and ambient mood inside the model") },
                    rgbGain:         { label: qsTr("RGB Output Gain"), hint: qsTr("Controls overall color and contrast punch from the neural decoder output") },
                    chromaBias:      { label: qsTr("Chroma Direction Bias"), hint: qsTr("Positive makes colors richer and livelier; negative keeps palette calm and restrained") },
                    lumaBias:        { label: qsTr("Luma Direction Bias"), hint: qsTr("Positive lifts overall clarity & brightness; negative deepens shadow tone") },
                    toneStyleBias:   { label: qsTr("Tone & Style Bias"), hint: qsTr("Shifts the internal network contrast and style curve") },
                    detailPass:      { label: qsTr("Multi-Scale Detail Pass"), hint: qsTr("Links multi-scale skip connections to control how much original fine structure passes through") },
                    temporalInertia: { label: qsTr("Temporal History Inertia"), hint: qsTr("Higher for steadier anti-flicker; lower for crisper response during fast camera motion") },
                    grainFloor:      { label: qsTr("Neural Grain Floor"), hint: qsTr("Balances neural denoising smoothness against film grain and micro-texture retention") },
                    edgeMaskWeight:  { label: qsTr("Edge & Mask Weight"), hint: qsTr("Adjusts model sensitivity to contour edges and portrait/foreground masks") }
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
                                text: qsTr("NR Tuning Studio")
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
                                        text: (modelData.residualStack ? qsTr("Residual Layer ") : qsTr("NR layer ")) + (index + 1)
                                              + (modelData.enabled === false ? qsTr(" (Off)") : "")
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
                                        text: qsTr("Hold to Compare Original")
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
                                text: qsTr("Reset to default")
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
                                tip: win.pinned ? qsTr("Unpin Window") : qsTr("Pin on Top")
                                onClicked: win.pinnedToggled(!win.pinned)
                            }
                            VButton {
                                icon: true
                                iconName: "x"
                                ghost: true
                                tip: qsTr("Close Studio")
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
                                text: qsTr("No NR Enhancement Layer in Chain")
                                color: Theme.t1
                                font.family: Theme.fontUi
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: qsTr("Add an NR enhancement layer to fine-tune all picture and neural engine parameters live in this studio.")
                                color: Theme.t3
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsSmall
                            }
                            VButton {
                                anchors.horizontalCenter: parent.horizontalCenter
                                primary: true
                                iconName: "plus"
                                text: qsTr("Add NR Enhancement Layer")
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
                                    text: qsTr("Workspaces")
                                    color: Theme.t3
                                    font.family: Theme.fontUi
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }

                                Repeater {
                                    model: [
                                        { id: "core",     icon: "wand",    title: qsTr("Sculpt Desk"), sub: qsTr("2D pad · Core & skin"), badge: "" },
                                        { id: "detail",   icon: "sliders", title: qsTr("Tone & Bands"), sub: qsTr("Residual · 13 bands"),   badge: (frame.nrLayer?.fineTune?.enabled ? qsTr("On") : "") },
                                        { id: "guard",    icon: "shield",  title: qsTr("Guard & Flicker"), sub: qsTr("9 guardrails · Temporal"),  badge: (frame.nrLayer?.correctionEnabled ? qsTr("On") : "") },
                                        { id: "neural",   icon: "cpu",     title: qsTr("Neural Sculpting"), sub: qsTr("12 core axes · 5-band EQ"),   badge: (frame.editedNeuralCount > 0 ? String(frame.editedNeuralCount) : "") },
                                        { id: "pipeline", icon: "layers",  title: qsTr("Pipeline"), sub: qsTr("Runtime · Res · Flow"),   badge: "" }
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
                                                text: frame.residualStack ? qsTr("Residual Layer %1").arg(win.activeLayerOrdinal) : qsTr("NR Layer %1").arg(win.activeLayerOrdinal)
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
                                                  ? qsTr("Reuses upstream NR (zero inference)")
                                                  : (frame.amdNr ? qsTr("AMD NR · %1").arg(frame.sizeLabel)
                                                                 : qsTr("Model %1 · %2").arg(frame.labModel === 1 ? "A" : frame.labModel === 2 ? "B" : "NR").arg(frame.sizeLabel))
                                            color: Theme.t3
                                            font.family: Theme.fontUi
                                            font.pixelSize: 11
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            visible: !frame.residualStack
                                            text: qsTr("Total %1 · Model %2")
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
                            // WORKSPACE 1: Texture Workbench (Upgraded 4-Plane 2D Pad + Core Sculpting + Skin)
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
                                                        text: qsTr("Multi-Plane 2D Texture Sculpt Pad")
                                                        color: Theme.t1
                                                        font.family: Theme.fontUi
                                                        font.pixelSize: Theme.fsBody
                                                        font.weight: Font.DemiBold
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                    Text {
                                                        text: qsTr("Wheel: %1 %2")
                                                              .arg(frame.activePad.zLabel)
                                                              .arg(frame.readLayerVal(frame.activePad.zKey, frame.activePad.zDef).toFixed(2))
                                                        color: Theme.accent
                                                        font.family: Theme.fontMono
                                                        font.pixelSize: 11
                                                    }
                                                    VButton {
                                                        text: qsTr("Reset Plane")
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
                                                    Text { text: qsTr("Quick Feel"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11 }
                                                    Repeater {
                                                        model: [
                                                            { id: "balanced", label: qsTr("Stock Balanced") },
                                                            { id: "cinema",   label: qsTr("Cinema Depth") },
                                                            { id: "crisp",    label: qsTr("Crisp & Clear") },
                                                            { id: "portrait", label: qsTr("Soft Portrait") }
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
                                            title: qsTr("Core Sculpting Controls")
                                            subtitle: frame.residualStack ? qsTr("Low-cost residual layer") : qsTr("Live update · No rebuild")
                                            StudioSliderRow {
                                                visible: !frame.residualStack
                                                spec: ({ key: "total", label: qsTr("Overall Enhancement Strength"), hint: qsTr("Overall multiplier (max 5.00, default 1.00)"), min: 0, max: 5, defaultValue: 1 })
                                                amount: frame.nrLayer.total ?? 1
                                                onEdited: v => frame.editLayer("total", v)
                                            }
                                            StudioSliderRow {
                                                visible: frame.residualStack
                                                spec: ({ key: "stackStrength", label: qsTr("Stack strength"), hint: qsTr("0 bypasses this layer, 1 applies full stack"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.stackStrength ?? 1
                                                onEdited: v => frame.editLayer("stackStrength", v)
                                            }
                                            StudioSliderRow {
                                                visible: !frame.residualStack
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                spec: ({ key: "intensity", label: qsTr("AI Model Strength"), hint: qsTr("Neural network intervention depth (0.00–1.00)"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.intensity ?? 1
                                                onEdited: v => frame.editLayer("intensity", v)
                                            }
                                            VRow {
                                                visible: !frame.residualStack && !frame.amdNr
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                label: qsTr("Visual Tone Preset")
                                                hint: qsTr("Switch native model style bias (0 Natural · 1 Cinematic · 2 Vivid)")
                                                VSeg {
                                                    options: [
                                                        { id: "0", label: qsTr("Natural") },
                                                        { id: "1", label: qsTr("Cinematic") },
                                                        { id: "2", label: qsTr("Vivid") }
                                                    ]
                                                    current: String(frame.nrLayer.style ?? 0)
                                                    onPicked: id => frame.editLayer("style", Number(id))
                                                }
                                            }
                                            StudioSliderRow {
                                                visible: !frame.residualStack && !frame.amdNr
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                spec: ({ key: "tone", label: qsTr("Local tone"), hint: qsTr("In-model local contrast and tonal shaping"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.tone ?? 1
                                                onEdited: v => frame.editLayer("tone", v)
                                            }
                                            StudioSliderRow {
                                                visible: !frame.residualStack && !frame.amdNr
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                spec: ({ key: "structure", label: qsTr("Local structure"), hint: qsTr("In-model fine texture and geometry definition"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.structure ?? 1
                                                onEdited: v => frame.editLayer("structure", v)
                                            }
                                        }

                                        StudioSectionCard {
                                            visible: !frame.residualStack && !frame.amdNr
                                            enabled: frame.runtimeAvailable
                                            opacity: enabled ? 1 : 0.45
                                            title: qsTr("Portrait Skin & HUD Protection")
                                            VRow {
                                                label: qsTr("Portrait Skin Refinement")
                                                hint: (frame.nrLayer.skin >= 0)
                                                      ? qsTr("Auto-mask linked (UseAutoMask=1), actively sculpting portrait skin in real time")
                                                      : qsTr("Handled automatically when off; fine-tune skin texture when on")
                                                VSwitch {
                                                    checked: frame.nrLayer.skin >= 0
                                                    onToggled: on => frame.editLayer("skin", on ? 1.0 : -1.0)
                                                }
                                            }
                                            StudioSliderRow {
                                                visible: frame.nrLayer.skin >= 0
                                                spec: ({ key: "skin", label: qsTr("Skin Texture Strength"), hint: qsTr("Lower is smoother, 1.00 is standard, higher keeps more skin micro-texture"), min: 0, max: 2, defaultValue: 1 })
                                                amount: Math.max(0, frame.nrLayer.skin)
                                                onEdited: v => frame.editLayer("skin", v)
                                            }
                                            VRow {
                                                label: qsTr("Force Smart Mask Manually")
                                                hint: qsTr("Enabled automatically with Portrait Skin; can also be toggled standalone for foreground/background masking")
                                                VSwitch {
                                                    checked: frame.nrLayer.autoMask || frame.nrLayer.skin >= 0
                                                    enabled: !(frame.nrLayer.skin >= 0)
                                                    opacity: enabled ? 1 : 0.65
                                                    onToggled: on => frame.editLayer("autoMask", on ? 1 : 0)
                                                }
                                            }
                                            VRow {
                                                label: qsTr("HUD & Text Anti-Smear")
                                                hint: qsTr("Protect game HUD and fine subtitle edge sharpness")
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
                            // WORKSPACE 2: Light, shadow and crossover (Residual Intensities + WebPad + Full 13-Param FineTune)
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
                                            title: qsTr("AI Detail Power (Residual Sculpting)")
                                            subtitle: qsTr("Max total power 5.00 · Supports web-pad view")
                                            VRow {
                                                label: qsTr("View Mode")
                                                VSeg {
                                                    options: [{ id: "list", label: qsTr("Sliders") }, { id: "web", label: qsTr("Web Pad") }]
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
                                            title: qsTr("Zonal Tone & Frequency Fine-Tune (13)")
                                            subtitle: qsTr("Radius scales automatically at 4K")
                                            VRow {
                                                label: qsTr("Enable Zonal & Frequency Fine-Tune")
                                                hint: qsTr("Independently tune shadow/midtone/highlight zones, 3 frequency bands, and safety caps")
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
                                                    model: [qsTr("Shadows / midtones / highlights response"), qsTr("Macro tone · micro-contrast · fine texture"), qsTr("Dark / bright edge halo suppression"), qsTr("Brighten / darken / chroma safety caps")]
                                                    delegate: VTag { required property string modelData; text: modelData }
                                                }
                                            }
                                            Repeater {
                                                model: (frame.nrLayer.fineTune?.enabled ?? false) ? [
                                                    {key:"shadows",label:qsTr("Shadow Region Response"),min:0,max:4,defaultValue:1},
                                                    {key:"midtones",label:qsTr("Midtone Dimensionality"),min:0,max:4,defaultValue:1},
                                                    {key:"highlights",label:qsTr("Highlight Region Response"),min:0,max:4,defaultValue:1},
                                                    {key:"tone",label:qsTr("Broad Form Shading"),min:0,max:4,defaultValue:1},
                                                    {key:"clarity",label:qsTr("Local Micro-Contrast"),min:0,max:4,defaultValue:1},
                                                    {key:"texture",label:qsTr("Fine Material Texture"),min:0,max:4,defaultValue:1},
                                                    {key:"radius",label:qsTr("Spatial Separation Radius"),min:1,max:4,defaultValue:2},
                                                    {key:"hue",label:qsTr("Hue Vibrance"),min:0,max:4,defaultValue:1},
                                                    {key:"darkHalo",label:qsTr("Dark Halo Suppression"),min:0,max:1,defaultValue:0},
                                                    {key:"brightHalo",label:qsTr("Bright Halo Suppression"),min:0,max:1,defaultValue:0},
                                                    {key:"maxBrighten",label:qsTr("Brighten Safety Ceiling (EV)"),hint:qsTr("0 = unlimited"),min:0,max:4,defaultValue:0},
                                                    {key:"maxDarken",label:qsTr("Darken Safety Ceiling (EV)"),hint:qsTr("0 = unlimited"),min:0,max:4,defaultValue:0},
                                                    {key:"maxChroma",label:qsTr("Chroma Safety Ceiling"),hint:qsTr("0 = unlimited"),min:0,max:2,defaultValue:0}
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
                                                text: qsTr("Reset All 13 Fine-Tune Parameters")
                                                ghost: true
                                                onClicked: frame.editLayer("fine.reset", 1)
                                            }
                                        }
                                    }
                                }
                            }

                            // =========================================================================
                            // WORKSPACE 3: Guardrail and Anti-Flicker (9-Param Anti-Distortion + Temporal Anti-Flicker)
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
                                            title: qsTr("Image Fidelity Guardrails")
                                            subtitle: frame.residualStack ? qsTr("Residual layer inherits upstream guardrails") : qsTr("Prevents color shift, blown highlights, crushed blacks, and flicker")
                                            Text {
                                                visible: frame.residualStack
                                                Layout.fillWidth: true
                                                wrapMode: Text.WordWrap
                                                text: qsTr("Low-cost residual layers reuse the upstream real NR layer's delta. Configure anti-distortion guardrails on that upstream NR layer.")
                                                color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12
                                            }
                                            VRow {
                                                visible: !frame.residualStack
                                                label: qsTr("Enable Anti-Distortion Guardrails")
                                                hint: qsTr("Prevents over-processing (skin color shift, blown sky, crushed shadows); keep off if you prefer the raw look")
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
                                                    model: [qsTr("Hue / chroma drift guard"), qsTr("Highlight roll-off · shadow crush guard"), qsTr("Smart auto / 9-axis manual spider pad"), qsTr("Coordinated temporal anti-flicker")]
                                                    delegate: VTag { required property string modelData; text: modelData }
                                                }
                                            }
                                            VRow {
                                                visible: !frame.residualStack && (frame.nrLayer.correctionEnabled ?? false)
                                                label: qsTr("Guard Mode")
                                                VSeg {
                                                    options: [{ id: "1", label: qsTr("Smart Auto") }, { id: "0", label: qsTr("Manual Fine-Tune") }]
                                                    current: (frame.nrLayer.correctionAuto ?? true) ? "1" : "0"
                                                    onPicked: id => frame.editLayer("correctionAuto", Number(id))
                                                }
                                            }
                                            StudioSliderRow {
                                                visible: !frame.residualStack && (frame.nrLayer.correctionEnabled ?? false) && (frame.nrLayer.correctionAuto ?? true)
                                                spec: ({ key: "correctionAmount", label: qsTr("Smart Guard Strength"), hint: qsTr("0 keeps raw changes, 1 applies full style-matched correction"), min: 0, max: 1, defaultValue: 1 })
                                                amount: frame.nrLayer.correctionAmount ?? 1
                                                onEdited: v => frame.editLayer("correctionAmount", v)
                                            }
                                            VRow {
                                                visible: !frame.residualStack && (frame.nrLayer.correctionEnabled ?? false) && !(frame.nrLayer.correctionAuto ?? true)
                                                label: qsTr("Manual View")
                                                VSeg {
                                                    options: [{ id: "list", label: qsTr("Sliders") }, { id: "web", label: qsTr("Web Pad") }]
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
                                                text: qsTr("Load recommended guard values for current style")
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
                                            title: qsTr("Temporal Anti-Flicker")
                                            subtitle: qsTr("Uses optical flow · Stabilizes foliage, fences, and fine text")
                                            VRow {
                                                label: qsTr("Enable Anti-Flicker")
                                                hint: (frame.nrLayer.correctionEnabled ?? false)
                                                      ? qsTr("Anti-distortion guardrails are on; temporal anti-flicker is managed automatically")
                                                      : qsTr("Reduces fine inter-frame shimmer on foliage, fences, and subtitles (requires optical flow)")
                                                VSwitch {
                                                    checked: frame.nrLayer.temporal ?? false
                                                    enabled: !(frame.nrLayer.correctionEnabled ?? false)
                                                    onToggled: on => frame.editLayer("temporal", on ? 1 : 0)
                                                }
                                            }
                                            VRow {
                                                visible: frame.nrLayer.temporal ?? false
                                                label: qsTr("Anti-Flicker Mode")
                                                hint: qsTr("Smart Follow fits most scenes; choose Static Priority for text/UI or Preserve Texture to avoid softening")
                                                VSelect {
                                                    enabled: !(frame.nrLayer.correctionEnabled ?? false)
                                                    options: [
                                                        {id:"1",label:qsTr("Static First (Steadier Text)")},
                                                        {id:"2",label:qsTr("Smart Follow (Default)")},
                                                        {id:"3",label:qsTr("Smart Boost (Stronger Anti-Flicker)")},
                                                        {id:"4",label:qsTr("Preserve Texture (Less Blur)")}
                                                    ]
                                                    value: options.find(o => Number(o.id) === frame.nrLayer.antiFlicker)?.label ?? qsTr("Smart Follow (Default)")
                                                    onPicked: id => frame.editLayer("antiFlicker", Number(id))
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // =========================================================================
                            // WORKSPACE 4: Neural Engine Tuning (Veyra Original 5-Band Depth EQ + 12 High-Impact Controls)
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
                                        title: qsTr("Neural Engine Sculpting Unavailable")
                                        Text {
                                            Layout.fillWidth: true
                                            wrapMode: Text.WordWrap
                                            color: Theme.t2
                                            font.family: Theme.fontUi
                                            font.pixelSize: 12
                                            text: frame.residualStack
                                                  ? qsTr("Low-cost residual layers do not run standalone neural inference. Switch to the upstream real NR layer to tune the neural engine.")
                                                  : qsTr("Neural Engine Sculpting is not supported by this NR runtime. Select RTX 20–50 · SF 310.9.16 (Model A or B) under Pipeline & Runtime.")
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
                                                            text: qsTr("Enable Neural Engine Sculpting · Model %1 (shared across same-model NR layers)").arg(frame.labModel === 1 ? qsTr("A · High Precision") : qsTr("B · Performance"))
                                                            color: Theme.t1
                                                            font.family: Theme.fontUi
                                                            font.pixelSize: Theme.fsBody
                                                            font.weight: Font.DemiBold
                                                        }
                                                        Text {
                                                            text: frame.labStatus.length > 0 ? frame.labStatus : qsTr("12 tested core axes + 5-band depth EQ — drag for live hot-reload, release to save")
                                                            color: Theme.t3
                                                            font.family: Theme.fontUi
                                                            font.pixelSize: 11
                                                            elide: Text.ElideRight
                                                            Layout.fillWidth: true
                                                        }
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                    VButton {
                                                        text: qsTr("Undo")
                                                        fontSize: Theme.fsSmall; implicitHeight: 26
                                                        enabled: frame.nrLayer.labCanUndo ?? false
                                                        onClicked: veyra.undoNrModelLab(frame.nrLayer.index, frame.labModel)
                                                    }
                                                    VButton {
                                                        text: qsTr("Copy Profile")
                                                        fontSize: Theme.fsSmall; implicitHeight: 26
                                                        onClicked: veyra.copyNrModelLabRecipe(frame.nrLayer.index, frame.labModel)
                                                    }
                                                    VButton {
                                                        text: qsTr("Paste Profile")
                                                        fontSize: Theme.fsSmall; implicitHeight: 26
                                                        onClicked: veyra.pasteNrModelLabRecipe(frame.nrLayer.index, frame.labModel, 0)
                                                    }
                                                    VButton {
                                                        text: qsTr("Reset All")
                                                        fontSize: Theme.fsSmall; implicitHeight: 26
                                                        onClicked: veyra.resetNrModelLab(frame.nrLayer.index, frame.labModel, -1)
                                                    }
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 6
                                                    Text { text: qsTr("Veyra Tuning Presets"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11 }
                                                    Repeater {
                                                        model: [
                                                            { id: "default", label: qsTr("Stock Balanced") },
                                                            { id: "cinema",  label: qsTr("Cinema Depth") },
                                                            { id: "crisp",   label: qsTr("Crisp Realism") },
                                                            { id: "vivid",   label: qsTr("Vivid") }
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
                                                        VButton { text: qsTr("Original"); fontSize: Theme.fsSmall; implicitHeight: 26; ghost: veyra.nrLabPreviewMode !== 3; onClicked: veyra.setNrLabPreviewMode(3, frame.nrLayer.index, frame.labModel) }
                                                        VButton { text: qsTr("Current Tuning"); fontSize: Theme.fsSmall; implicitHeight: 26; ghost: veyra.nrLabPreviewMode !== 0; onClicked: veyra.setNrLabPreviewMode(0, frame.nrLayer.index, frame.labModel) }
                                                        VButton { text: qsTr("Previous Tuning"); fontSize: Theme.fsSmall; implicitHeight: 26; ghost: veyra.nrLabPreviewMode !== 2; enabled: frame.nrLayer.labCanUndo ?? false; onClicked: veyra.setNrLabPreviewMode(2, frame.nrLayer.index, frame.labModel) }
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
                                                title: qsTr("Neural Backbone Drive (3)")
                                                subtitle: qsTr("High-impact global semantics & source-vs-AI balance")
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
                                                title: qsTr("Structure, Temporal & Grain DNA (4)")
                                                subtitle: qsTr("Source texture pass-through, temporal stability & film grain")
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
                                                title: qsTr("Tone & Color DNA (5)")
                                                subtitle: qsTr("In-network base lighting depth and color style bias")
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
                            // WORKSPACE 5: Pipeline and Operations (Backend, Model A/B, Resolution, Motion, Order, Layer Actions)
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
                                            title: qsTr("Inference Engine & Internal Resolution")
                                            subtitle: qsTr("Changing runtime or resolution rebuilds the NR pipeline")
                                            VRow {
                                                visible: frame.residualStack || (frame.nrLayer.stackAvailable ?? false)
                                                label: qsTr("Low-cost residual layer")
                                                hint: frame.residualStack && !(frame.nrLayer.stackHasBase ?? false)
                                                      ? qsTr("Currently bypassed. Place this layer after a real NR layer.")
                                                      : qsTr("Reuses the changes from the current NR segment and skips this layer’s model inference")
                                                VSwitch {
                                                    checked: frame.residualStack
                                                    onToggled: on => frame.editLayer("residualStack", on ? 1 : 0)
                                                }
                                            }
                                            VRow {
                                                visible: !frame.residualStack
                                                label: qsTr("NR version")
                                                hint: qsTr("Shared by the whole chain · switching rebuilds the NR pipeline")
                                                VSelect {
                                                    implicitWidth: 204
                                                    value: frame.nrLayer.runtime === 4 ? frame.amdRuntimeLabel
                                                           : frame.nrLayer.runtime === 3 ? qsTr("RTX 50 · NVIDIA original")
                                                           : "RTX 20–50 · SF 310.9.16"
                                                    options: veyra.nrRuntimeChoices || [
                                                        {id:"2",label:"RTX 20–50 · SF 310.9.16"},
                                                        {id:"3",label:qsTr("RTX 50 · NVIDIA original")},
                                                        {id:"4",label:qsTr("RX 7000 / 9000 · AMD NR (experimental)")}
                                                    ]
                                                    onPicked: id => frame.editLayer("runtime", Number(id))
                                                }
                                            }
                                            VRow {
                                                visible: !frame.residualStack
                                                label: qsTr("Performance Model (Model B)")
                                                hint: frame.amdNr ? qsTr("On: lightweight Small model; Off: full high-precision model")
                                                                  : qsTr("On: lightweight Model B (~25–40% faster); Off: high-precision Model A")
                                                enabled: (frame.nrLayer.runtime === 2 || frame.amdNr) && frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                VSwitch {
                                                    checked: frame.nrLayer.performance ?? true
                                                    onToggled: on => frame.editLayer("performance", on ? 1 : 0)
                                                }
                                            }
                                            VRow {
                                                visible: !frame.residualStack
                                                label: qsTr("Internal processing resolution")
                                                hint: qsTr("Internal downscale · Output resolution stays unchanged")
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                VSelect {
                                                    value: frame.manualSize ? qsTr("Manual")
                                                           : (frame.sizeChoices.find(o => Number(o.id) === frame.nrLayer.sizePolicy)?.label ?? qsTr("Unknown"))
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
                                                label: qsTr("Manual Scale")
                                                hint: qsTr("Applies on release · Scales width & height proportionally")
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
                                                text: qsTr("Auto scales 100%–40% by GPU load; prebuilt instances use ~1.7 GB extra VRAM.") +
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
                                            title: qsTr("Motion Estimation & Pipeline Order")
                                            VRow {
                                                label: qsTr("NR motion source")
                                                hint: qsTr("Shared by the whole chain; anti-flicker still needs optical flow when on")
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                VSeg {
                                                    options: [{ id: "0", label: qsTr("Zero motion") }, { id: "1", label: qsTr("Optical flow") }]
                                                    current: String(veyra.nrMotionSource)
                                                    onPicked: id => veyra.nrMotionSource = Number(id)
                                                }
                                            }
                                            VRow {
                                                visible: !veyra.isImage && veyra.nrUsesOpticalFlow
                                                         && veyra.opticalFlowChoice === 0 && Support.available(veyra, "flow0")
                                                enabled: frame.runtimeAvailable
                                                opacity: enabled ? 1 : 0.45
                                                label: qsTr("NVIDIA optical flow grid")
                                                hint: qsTr("Shared across the chain · Changing this rebuilds optical flow resources")
                                                value: veyra.activeNvidiaFlowGrid > 0
                                                       ? qsTr("Active grid %1×%2").arg(veyra.activeNvidiaFlowGrid).arg(veyra.activeNvidiaFlowGrid) : ""
                                                VSeg {
                                                    options: [{ id: "4", label: "4×4" }, { id: "2", label: "2×2" }, { id: "1", label: "1×1" }]
                                                    current: String(veyra.nvidiaFlowGrid)
                                                    onPicked: id => veyra.nvidiaFlowGrid = Number(id)
                                                }
                                            }
                                            VRow {
                                                label: qsTr("Enhance Before Upscale (Lighter GPU)")
                                                hint: qsTr("Runs NR before super-resolution (lower latency & GPU cost); turn off for maximum cinema detail")
                                                VSwitch {
                                                    checked: veyra.lowLatency
                                                    onToggled: on => veyra.lowLatency = on
                                                }
                                            }
                                        }

                                        StudioSectionCard {
                                            title: qsTr("Layer Management")
                                            Flow {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                VButton {
                                                    iconName: "copy"
                                                    text: qsTr("Copy this layer")
                                                    enabled: win.allLayers.length < 4
                                                    onClicked: {
                                                        const nextIdx = veyra.duplicateNrLayer(frame.nrLayer.index)
                                                        if (nextIdx >= 0) win.targetNodeIndex = nextIdx
                                                    }
                                                }
                                                VButton {
                                                    iconName: "reset"
                                                    text: qsTr("Reset This Layer")
                                                    onClicked: veyra.resetNrLayer(frame.nrLayer.index)
                                                }
                                                VButton {
                                                    iconName: "trash"
                                                    text: qsTr("Delete this layer")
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
