.pragma library

// Veyra-original Neural Engine Sculpting schema, distilled from empirical RTX 5070
// 254-axis pixel-delta sweeps (Model A: 168 axes, Model B: 86 axes).
// All 86 imperceptible BlockPosition/BlockTemperature axes (<1.6/255) and ~18
// low-impact internal attention axes (<1.7/255) are intentionally excluded.

function depthBands(model) {
    if (model === 1) {
        return [
            { key: "shallow",  ids: [304, 305, 306, 307, 308, 309, 310] },
            { key: "mid",      ids: [311, 312, 313, 314, 315, 316, 317, 318, 319] },
            { key: "context",  ids: [327, 328, 335, 336, 337, 338, 339, 340, 341, 342] },
            { key: "deep",     ids: [357, 358, 359, 360, 361, 362, 363, 364, 365, 366, 367, 368] },
            { key: "crisp",    ids: [369, 370, 371, 372, 373] }
        ]
    }
    if (model === 2) {
        return [
            { key: "shallow",  ids: [470, 471, 472, 473] },
            { key: "mid",      ids: [474, 475, 476, 477] },
            { key: "context",  ids: [478, 479, 480, 481, 482, 483, 484, 485, 486, 487, 488, 489, 490] },
            { key: "deep",     ids: [491, 492, 493, 494, 495, 496] },
            { key: "crisp",    ids: [497, 498, 499] }
        ]
    }
    return []
}

// 12 high-impact Veyra-original core controls unified across Model A and Model B.
function coreControlMaps(model) {
    const isA = (model === 1)
    if (model !== 1 && model !== 2) return []
    return [
        // Group 0: Backbone Drive
        {
            key: "semantic", group: 0, min: 0.5, max: 1.5, neutral: 1.0,
            primaryId: isA ? 173 : 465,
            targets: [{ id: isA ? 173 : 465, mode: "direct", scale: 1.0 }]
        },
        {
            key: "tension", group: 0, min: 0.5, max: 1.5, neutral: 1.0,
            primaryId: isA ? 172 : 464,
            targets: [{ id: isA ? 172 : 464, mode: "direct", scale: 1.0 }]
        },
        {
            key: "sourceAnchor", group: 0, min: 0.4, max: 1.6, neutral: 1.0,
            primaryId: isA ? 301 : 467,
            targets: [
                { id: isA ? 301 : 467, mode: "direct", scale: 1.0 },
                { id: isA ? 170 : 462, mode: "direct", scale: 0.75 }
            ]
        },
        // Group 1: Tone & Color DNA
        {
            key: "baseLighting", group: 1, min: 0.4, max: 1.6, neutral: 1.0,
            primaryId: isA ? 169 : 461,
            targets: [{ id: isA ? 169 : 461, mode: "direct", scale: 1.0 }]
        },
        {
            key: "rgbGain", group: 1, min: 0.4, max: 1.6, neutral: 1.0,
            primaryId: isA ? 152 : 445,
            targets: [{ id: isA ? 152 : 445, mode: "direct", scale: 1.0 }]
        },
        {
            key: "chromaBias", group: 1, min: -1.5, max: 1.5, neutral: 0.0,
            primaryId: isA ? 146 : 439,
            targets: [{ id: isA ? 146 : 439, mode: "direct", scale: 1.0 }]
        },
        {
            key: "lumaBias", group: 1, min: -1.5, max: 1.5, neutral: 0.0,
            primaryId: isA ? 147 : 440,
            targets: [{ id: isA ? 147 : 440, mode: "direct", scale: 1.0 }]
        },
        {
            key: "toneStyleBias", group: 1, min: -1.5, max: 1.5, neutral: 0.0,
            primaryId: isA ? 144 : 437,
            targets: isA
                ? [{ id: 144, mode: "direct", scale: 1.0 }, { id: 143, mode: "direct", scale: 0.55 }]
                : [{ id: 437, mode: "direct", scale: 1.0 }]
        },
        // Group 2: Structure, Temporal & Grain DNA
        {
            key: "detailPass", group: 2, min: 0.4, max: 1.6, neutral: 1.0,
            primaryId: isA ? 167 : 459,
            targets: [
                { id: isA ? 167 : 459, mode: "direct", scale: 1.0 },
                { id: isA ? 166 : 458, mode: "direct", scale: 0.85 },
                { id: isA ? 168 : 460, mode: "direct", scale: 0.85 }
            ]
        },
        {
            key: "temporalInertia", group: 2, min: 0.4, max: 1.6, neutral: 1.0,
            primaryId: isA ? 302 : 468,
            targets: [{ id: isA ? 302 : 468, mode: "direct", scale: 1.0 }]
        },
        {
            key: "grainFloor", group: 2, min: 0.4, max: 1.6, neutral: 1.0,
            primaryId: isA ? 300 : 466,
            targets: [
                { id: isA ? 300 : 466, mode: "direct", scale: 1.0 },
                { id: isA ? 148 : 441, mode: "offsetFromOne", scale: 0.5 }
            ]
        },
        {
            key: "edgeMaskWeight", group: 2, min: 0.4, max: 1.6, neutral: 1.0,
            primaryId: isA ? 157 : 449,
            targets: isA
                ? [
                    { id: 157, mode: "direct", scale: 1.0 },
                    { id: 153, mode: "direct", scale: 0.7 },
                    { id: 145, mode: "offsetFromOne", scale: 0.5 }
                  ]
                : [
                    { id: 449, mode: "direct", scale: 1.0 },
                    { id: 438, mode: "offsetFromOne", scale: 0.5 }
                  ]
        }
    ]
}

function indexAxes(axes) {
    const byId = {}
    if (!axes) return byId
    for (let i = 0; i < axes.length; ++i) byId[axes[i].id] = axes[i]
    return byId
}

function readControlValue(ctrl, axisMap) {
    const a = axisMap[ctrl.primaryId]
    if (!a) return ctrl.neutral
    return Math.max(ctrl.min, Math.min(ctrl.max, Number(a.value)))
}

function buildControlEdits(ctrl, val) {
    const edits = []
    const clamped = Math.max(ctrl.min, Math.min(ctrl.max, Number(val)))
    for (let i = 0; i < ctrl.targets.length; ++i) {
        const t = ctrl.targets[i]
        let out = clamped
        if (t.mode === "offsetFromOne") {
            out = (clamped - 1.0) * t.scale
        } else if (ctrl.neutral === 1.0) {
            out = 1.0 + (clamped - 1.0) * t.scale
        } else {
            out = clamped * t.scale
        }
        edits.push({ id: t.id, value: Math.round(out * 1000) / 1000 })
    }
    return edits
}

function readBandValue(band, axisMap) {
    if (!band || !band.ids || band.ids.length === 0) return 1.0
    let sum = 0.0
    let count = 0
    for (let i = 0; i < band.ids.length; ++i) {
        const a = axisMap[band.ids[i]]
        if (a) { sum += Number(a.value); ++count }
    }
    if (count === 0) return 1.0
    return Math.max(0.5, Math.min(1.5, sum / count))
}

function buildBandEdits(band, val) {
    const edits = []
    if (!band || !band.ids) return edits
    const clamped = Math.round(Math.max(0.5, Math.min(1.5, Number(val))) * 1000) / 1000
    for (let i = 0; i < band.ids.length; ++i)
        edits.push({ id: band.ids[i], value: clamped })
    return edits
}

function countEditedSculpt(model, axisMap) {
    let n = 0
    const ctrls = coreControlMaps(model)
    for (let i = 0; i < ctrls.length; ++i) {
        if (Math.abs(readControlValue(ctrls[i], axisMap) - ctrls[i].neutral) > 0.008) ++n
    }
    const bands = depthBands(model)
    for (let i = 0; i < bands.length; ++i) {
        if (Math.abs(readBandValue(bands[i], axisMap) - 1.0) > 0.008) ++n
    }
    return n
}

// Veyra original curated presets (returns full neutral-reset + preset batch edits).
function buildPresetEdits(model, presetId) {
    const ctrls = coreControlMaps(model)
    const bands = depthBands(model)
    const byKey = {}
    for (let i = 0; i < ctrls.length; ++i) byKey[ctrls[i].key] = ctrls[i]
    const bandByKey = {}
    for (let i = 0; i < bands.length; ++i) bandByKey[bands[i].key] = bands[i]

    const values = {}
    const bandVals = {}
    if (presetId === "cinema") {
        values.semantic = 1.06
        values.baseLighting = 1.15
        values.lumaBias = -0.14
        values.chromaBias = 0.12
        values.toneStyleBias = -0.08
        bandVals.shallow = 1.05
        bandVals.deep = 1.12
    } else if (presetId === "crisp") {
        values.tension = 1.06
        values.sourceAnchor = 1.10
        values.detailPass = 1.20
        values.edgeMaskWeight = 1.12
        bandVals.shallow = 1.12
        bandVals.crisp = 1.15
    } else if (presetId === "vivid") {
        values.rgbGain = 1.14
        values.chromaBias = 0.24
        values.lumaBias = 0.14
        values.toneStyleBias = 0.16
        bandVals.deep = 1.08
        bandVals.crisp = 1.08
    }
    const edits = []
    for (let i = 0; i < ctrls.length; ++i) {
        const c = ctrls[i]
        const v = values.hasOwnProperty(c.key) ? values[c.key] : c.neutral
        const sub = buildControlEdits(c, v)
        for (let j = 0; j < sub.length; ++j) edits.push(sub[j])
    }
    for (let i = 0; i < bands.length; ++i) {
        const b = bands[i]
        const v = bandVals.hasOwnProperty(b.key) ? bandVals[b.key] : 1.0
        const sub = buildBandEdits(b, v)
        for (let j = 0; j < sub.length; ++j) edits.push(sub[j])
    }
    return edits
}
