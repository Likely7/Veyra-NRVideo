// SPDX-License-Identifier: GPL-3.0-only
// Native Qt Quick 6 police dispatch subtitle & tactical status overlay for Veyra.
//
// Design contract:
//   * Pure presentation component: accepts only videoRect, caption, status,
//     currentTimeSec, and display options. No ASR, no demo controls, no private
//     Veyra C++ bridge dependencies.
//   * Strictly anchored to `videoRect` (actual displayed video frame inside the
//     player viewport), surviving window resize, fullscreen, and letterbox bars.
//   * Never grabs keyboard focus or intercepts pointer input. Marks visible
//     plates with `videoCover: true` and `passiveVideoCover: true` so Veyra's
//     native D3D12 video-cutout host renders them above the picture without
//     blocking video clicks or playback controls.
//   * Only `status` (confirmed dispatch facts) updates the status indicator;
//     provisional `caption` updates never alter status facts or cause horizontal
//     line jumping.

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Item {
    id: root
    objectName: "policeOverlay"

    // --- 1. Geometry anchored to actual video content rect -----------------
    // Callers pass the displayed video rect in this item's coordinate space
    // (excluding letterbox/pillarbox bars). Defaults to filling parent.
    property rect videoRect: Qt.rect(0, 0, width, height)
    property real topInset: 0       // Optional extra inset (e.g., pinned TopDock)
    property real bottomInset: 0    // Optional extra inset (e.g., transport bar)
    property bool reducedMotion: false

    // --- 2. Coexistence with Veyra GameSub & native GTA subtitles ----------
    // Matches Veyra's GameSubPosition: "belowOfficial" | "aboveOfficial" | "top" | "none"
    property string gameSubPosition: "belowOfficial"
    property bool gameSubActive: false

    // --- 3. Display preferences --------------------------------------------
    property bool showStatus: true
    property bool showCaption: true
    property bool showSourceText: false     // Optional English original, OFF by default
    property real factExpireSec: 45         // Freshness threshold; silence never erases reported facts
    property real majorEventDurationSec: 6.5

    // --- 4. Simulation / playback clock (seconds) --------------------------
    property real currentTimeSec: 0

    // --- 5. Fingerprint caption input (candidate or confirmed) -----------------
    // Shape:
    //   {
    //     visible: bool,
    //     provisional: bool,
    //     stableText: string,        // confirmed prefix (pinned at left)
    //     provisionalText: string,   // trailing tentative hypothesis
    //     text: string,              // full Chinese text (fallback)
    //     sourceText: string,        // optional English original
    //     speakerRole: string,       // dispatcher/officer; explicit recording metadata
    //     updatedAt: real
    //   }
    property var caption: null

    // --- 6. Confirmed dispatch facts ONLY (independent timestamps) ---------
    // Shape:
    //   {
    //     visual:     { state, detail, updatedAt }, // visual/regained/lost/reported/suspected
    //     search:     { state, updatedAt }, // active/ordered/standdown
    //     appearances: [ { subjectId, name, identityConfirmed, description, marking, updatedAt } ],
    //     appearance: { description, marking, updatedAt }, // legacy unattributed single report
    //     threat:     { label, certainty, updatedAt },
    //     tracker:    { active, state, hasNewLocation, label, updatedAt },
    //     location:   { place, direction, heading, source, updatedAt }, // directions kept as metadata only
    //     mobility:   { mode, model, vehicleClass, description, colorKey, colorLabel,
    //                   modelUpdatedAt, vehicleClassUpdatedAt, colorKeyUpdatedAt,
    //                   updatedAt },
    //     suspects:   { state, label, identified, updatedAt }, // identified/multiple/split
    //     deployments: [ { unit, stage, label, updatedAt } ],
    //     majorEvent: { kind, label, updatedAt }
    //   }
    property var status: null

    // Non-interactive guarantee: never steal focus or block Veyra mouse events
    focus: false
    activeFocusOnTab: false
    enabled: false

    // Lay out once in 1080p game coordinates, then scale with the picture.
    // Window size never changes the displayed facts, typography or wrapping.
    readonly property real vW: Math.max(0, videoRect.width)
    readonly property real vH: Math.max(0, videoRect.height)
    readonly property real hudScale: Math.min(vW/1920, vH/1080)
    readonly property real designWidth: hudScale > 0 ? vW/hudScale : 1920
    readonly property real designHeight: hudScale > 0 ? vH/hudScale : 1080
    readonly property bool hasVideoArea: hudScale > 0
    readonly property string layoutMode: "proportional"
    readonly property int pxHeadline: 17
    readonly property int pxBody: 14
    readonly property int pxMeta: 12
    readonly property int pxCaption: 19
    readonly property int pxSource: 14
    // Shared grid: label, optional glyph, value and a right-aligned age column.
    readonly property int labelColumnWidth: 50
    readonly property int glyphColumnWidth: 14
    readonly property int factGap: 7
    readonly property real chipHeight: Math.ceil(metaMetrics.height) + 6
    readonly property real smallBadgeHeight: Math.ceil(smallMetaMetrics.height) + 4
    readonly property real ageColumnWidth: {
        const facts = [visualObj,searchObj,mobilityObj,locationObj].concat(appearanceItems || [], clothingRows || [])
        return Math.ceil(Math.max(0,...facts.filter(f => f != null).map(f => ageMetrics.advanceWidth(formatAge(f.updatedAt,false)))))
    }
    FontMetrics { id: metaMetrics; font.family: root.uiFont; font.pixelSize: root.pxMeta }
    FontMetrics { id: smallMetaMetrics; font.family: root.uiFont; font.pixelSize: Math.max(11,root.pxMeta-1) }
    FontMetrics { id: ageMetrics; font.family: root.monoFont; font.pixelSize: root.pxMeta }

    readonly property string uiFont: Qt.platform.os === "osx" ? "PingFang SC"
                                   : Qt.platform.os === "windows" ? "Microsoft YaHei UI"
                                   : "Noto Sans SC"
    readonly property string monoFont: Qt.platform.os === "osx" ? "Menlo"
                                     : Qt.platform.os === "windows" ? "Consolas"
                                     : "monospace"

    function dur(ms) { return reducedMotion ? 0 : ms }
    readonly property int radiusPanel: 2
    readonly property int radiusBadge: 1
    readonly property int animEnterMs: 150
    readonly property int animExitMs: 200

    // Wanted HUD reference: neutral white/grey and the dark red seen in the
    // official 4K footage. These are display reference colors, not engine RGB specs.
    readonly property color wantedWhite: "#FFFFFF"
    readonly property color wantedGrey: "#999999"
    readonly property color wantedRed: "#7A1918"
    readonly property color wantedInactive: "#151418"
    readonly property var wantedStyleObj: status && status.wantedStyle
        && reportedFact(status.wantedStyle) !== null && isFreshEnough(status.wantedStyle.updatedAt)
        ? status.wantedStyle : null
    readonly property string wantedDisplayState: wantedStyleObj ? String(wantedStyleObj.state || "")
        : isVisualConfirmed ? "pursuit" : "responding"
    readonly property bool wantedHeat: ["heat_known","heat_unknown"].indexOf(wantedDisplayState) >= 0
    readonly property bool wantedOutline: ["reported","heat_unknown"].indexOf(wantedDisplayState) >= 0
    readonly property color wantedTone: wantedDisplayState === "inactive" ? wantedInactive : wantedHeat ? wantedRed
        : ["pursuit","reported"].indexOf(wantedDisplayState) >= 0 ? wantedWhite : wantedGrey
    property real wantedPulse: 1
    SequentialAnimation on wantedPulse {
        running: root.wantedDisplayState === "visual_lost" && !root.reducedMotion && root.hasAnyStatus
        loops: Animation.Infinite
        NumberAnimation { to: 0; duration: 500 }
        NumberAnimation { to: 1; duration: 500 }
    }
    readonly property color wantedRailTone: wantedDisplayState === "visual_lost"
        ? Qt.rgba((153+102*wantedPulse)/255,(153+102*wantedPulse)/255,(153+102*wantedPulse)/255,1)
        : wantedTone
    function tintAlpha(color, alpha) {
        const c = Qt.darker(color, 1)
        return Qt.rgba(c.r,c.g,c.b,alpha)
    }
    readonly property color cPlateBg:       Qt.rgba(0.063,0.063,0.063,0.87)
    readonly property color cCaptionBg:     Qt.rgba(0.055,0.055,0.055,0.86)
    readonly property color cPlateStroke:   tintAlpha(wantedTone,wantedHeat || wantedOutline ? 0.78 : 0.22)
    readonly property color cFrameStroke:   cPlateStroke
    readonly property color cDivider:       Qt.rgba(1,1,1,0.13)
    readonly property color cInkPrimary:    wantedWhite
    readonly property color cInkSecondary:  "#C4C4C4"
    readonly property color cSourceText:    "#C4C4C4"
    readonly property color cInkMuted:      wantedGrey
    readonly property color cInkStale:      "#777777"
    readonly property color cInkProvisional:"#AAAAAA"
    readonly property color cVisualLocked:  wantedWhite
    readonly property color cVisualLost:    wantedGrey
    readonly property color cSearch:        wantedGrey
    readonly property color cTracker:       wantedWhite
    readonly property color cTrackerBg:     Qt.rgba(1,1,1,0.06)
    readonly property color cTrackerBorder: Qt.rgba(1,1,1,0.24)
    readonly property color cRadioAccent:   wantedWhite
    readonly property color cRadioDraft:    wantedGrey
    readonly property color cNeutral:       wantedGrey
    readonly property color cDangerBg:      Qt.rgba(0.16,0.045,0.045,0.92)
    readonly property color cWarnBg:        cPlateBg

    // --- Helper functions for independent fact timing & formatting ---------
    function ageSec(updatedAt) {
        if (updatedAt === undefined || updatedAt === null || isNaN(updatedAt)) return -1
        return currentTimeSec - Number(updatedAt)
    }

    function isFreshEnough(updatedAt, maxSec) {
        const a = ageSec(updatedAt)
        return a >= 0 && a <= (maxSec !== undefined ? maxSec : factExpireSec)
    }

    function formatAge(updatedAt, shortMode) {
        const a = ageSec(updatedAt)
        if (a < 0) return ""
        const s = Math.floor(a)
        if (s < 1) return shortMode ? "刚刚" : "刚刚"
        return shortMode ? (s + "s") : (s + "秒前")
    }

    function ageInk(updatedAt) {
        const a = ageSec(updatedAt)
        if (a < 0) return cInkMuted
        if (a < 5) return "#E5E5E5"
        if (a < 18) return cInkSecondary
        return cInkStale
    }

    function factValueInk(updatedAt, forceMuted) {
        const a = ageSec(updatedAt)
        if (forceMuted) return a < 18 ? cInkSecondary : cInkMuted
        if (a < 10) return cInkPrimary
        if (a < 24) return "#D3D3D7"
        return "#A5ACB5"
    }

    function escapeHtml(str) {
        if (!str) return ""
        return String(str)
            .replace(/&/g, "&amp;")
            .replace(/</g, "&lt;")
            .replace(/>/g, "&gt;")
            .replace(/\r?\n/g, "<br/>")
    }

    function sourceLabel(src) {
        switch (src) {
        case "officer": return "警员目视"
        case "witness": return "目击来电"
        case "cctv":    return "监控录像"
        case "tracker": return "追踪器"
        default:        return ""
        }
    }

    function sourceShortLabel(src) {
        switch (src) {
        case "officer": return "警员"
        case "witness": return "来电"
        case "cctv":    return "监控"
        case "tracker": return "追踪"
        default:        return ""
        }
    }

    // Reported facts are retained. Only freshness changes as time passes.
    // Expiration of a UI highlight must never imply that police forgot a fact.
    function reportedFact(value) {
        return value && value.updatedAt !== undefined && ageSec(value.updatedAt) >= 0 ? value : null
    }
    readonly property var visualObj: status && status.visual && status.visual.state
                                      ? reportedFact(status.visual) : null
    readonly property var searchObj: status && status.search && status.search.state
                                      ? reportedFact(status.search) : null
    readonly property string visualState: visualObj ? String(visualObj.state) : ""
    readonly property bool visualStale: visualObj !== null && !isFreshEnough(visualObj.updatedAt)
    readonly property bool isVisualConfirmed: !visualStale && (visualState === "visual" || visualState === "regained")
    readonly property bool isVisualLost: visualState === "lost"
    readonly property bool isStandDown: searchObj !== null && searchObj.state === "standdown"
    readonly property color visualAccent: wantedStyleObj !== null ? wantedRailTone : visualStale ? cNeutral
        : isVisualConfirmed ? cVisualLocked
        : visualState === "lost" || visualState === "suspected" ? cVisualLost
        : searchObj !== null && searchObj.state === "active" ? cSearch : cRadioAccent
    readonly property bool visualRailDashed: wantedStyleObj !== null ? false : visualStale || visualState === "lost"
                                               || visualState === "suspected" || visualState === "reported"
    readonly property string visualIconState: visualState
    readonly property string visualStateLabel: {
        switch (visualState) {
        case "visual": return "报告目视"
        case "regained": return "恢复目视"
        case "lost": return "失去目视"
        case "reported": return visualObj.source === "cctv" ? "监控发现" : "接报发现"
        case "suspected": return "疑似发现"
        default: return visualObj && visualObj.detail ? String(visualObj.detail)
                       : searchObj ? (isStandDown ? "各单位撤回" : "搜索通报") : ""
        }
    }
    readonly property string visualHeadline: visualStale ? "末次：" + visualStateLabel : visualStateLabel
    readonly property string searchLabel: {
        if (!searchObj) return ""
        switch (searchObj.state) {
        case "active": return "继续搜索"
        case "ordered": return "已下达搜索指令"
        case "standdown": return "已下达撤回指令"
        default: return searchObj.label || ""
        }
    }
    // Merge compatible simultaneous reports, preserving distinct clocks when
    // the reports were made at different times. Never imply search from sight loss.
    readonly property bool mergeSearch: visualObj !== null && searchObj !== null
        && searchObj.state === "active" && visualState === "lost"
    readonly property bool searchSharesClock: mergeSearch && visualObj.updatedAt === searchObj.updatedAt
    readonly property string headerLabel: visualHeadline + (mergeSearch ? " · " + searchLabel : "")

    readonly property var trackerObj: status && status.tracker && status.tracker.state
                                       ? reportedFact(status.tracker) : null
    readonly property bool trackerLost: trackerObj !== null && trackerObj.state === "lost"
    readonly property bool trackerStale: trackerObj !== null && !isFreshEnough(trackerObj.updatedAt)
    readonly property bool trackerMuted: trackerLost || trackerStale
    readonly property bool trackerHasNewLoc: trackerObj !== null && trackerObj.hasNewLocation === true
    readonly property string trackerLabel: trackerStale
        ? (trackerLost ? "信号丢失（旧通报）" : trackerObj.state === "restored" ? "信号恢复（旧通报）" : "追踪信号（旧通报）")
        : trackerObj ? String(trackerObj.label ||
        (trackerLost ? "追踪信号已丢失" : trackerObj.state === "restored" ? "追踪信号已恢复" : "追踪信号正常")) : ""
    readonly property var locationObj: status && status.location && String(status.location.place || "").trim()
                                        ? reportedFact(status.location) : null
    readonly property var mobilityObj: status && status.mobility && (status.mobility.description || status.mobility.mode)
                                        ? reportedFact(status.mobility) : null
    readonly property string mobilityLabel: mobilityObj
        ? String(mobilityObj.description || mobilityObj.model || mobilityObj.vehicleClass
                 || (mobilityObj.mode === "foot" ? "徒步" : "未知车辆")) : "未知车辆"
    readonly property var appearanceItems: {
        if (!status) return []
        // An explicit list, including [], is authoritative. Never resurrect an
        // old aggregate description after the caller has cleared the people.
        const candidates = status.appearances != null ? status.appearances
            : status.appearance ? [status.appearance] : []
        return candidates.filter(item => item && (item.description || item.marking) && reportedFact(item) !== null)
    }
    // Kept for existing single-report callers; all rendering uses the list.
    readonly property var appearanceObj: appearanceItems.length > 0 ? appearanceItems[0] : null
    readonly property var clothingRows: {
        const rows = [], labels = {top: "上装", bottom: "下装", fullBody: "全身", headgear: "头部"}
        for (const person of (status && status.clothing || [])) {
            for (const key of ["headgear", "top", "fullBody", "bottom"]) {
                const part = person.parts ? person.parts[key] : null
                if (!part || !part.description || reportedFact(part) === null) continue
                rows.push({part: key, label: labels[key], subjectId: person.subjectId,
                    description: String(part.type || ""), colorKey: part.colorKey || "",
                    colorLabel: part.colorLabel || "", updatedAt: part.updatedAt})
            }
        }
        return rows
    }
    readonly property var appearanceColumns: {
        const columns = appearanceItems.map(p => Object.assign({}, p, {rows: []}))
        for (const person of (status && status.clothing || [])) {
            const rows = clothingRows.filter(r => r.subjectId === person.subjectId)
            if (!rows.length) continue
            let found = person.subjectId !== "unattributed"
                ? columns.find(p => p.subjectId === person.subjectId) : null
            if (found) found.rows = rows
            else columns.push(Object.assign({}, person, {rows: rows,
                updatedAt: Math.min(...rows.map(r => r.updatedAt))}))
        }
        const rank = {suspect_a: 0, suspect_b: 1, suspect_c: 2, suspect_single: 3}
        return columns.sort((a,b) => (rank[a.subjectId] ?? 4) - (rank[b.subjectId] ?? 4))
    }
    readonly property var clothingAnatomy: ["headgear", "top", "fullBody", "bottom"]
        .filter(key => clothingRows.some(r => r.part === key))
    readonly property real personColumnWidth: (330 - (appearanceColumns.length > 1 ? 16 : 0))
        / Math.min(2, Math.max(1, appearanceColumns.length))
    FontMetrics { id: clothingMetrics; font.family: root.uiFont; font.pixelSize: root.pxBody }
    function clothingBandHeight(key) {
        const rows = clothingRows.filter(r => r.part === key)
        const lines = Math.max(1, ...rows.map(r => Math.ceil(clothingMetrics.advanceWidth(r.description)
            / Math.max(1, personColumnWidth))))
        return Math.ceil(lines * clothingMetrics.height + 6)
    }
    function clothingInk(part) {
        // Color is encoded only in the garment name. Patterns/finishes have no
        // swatch or label. Lift dark hues for legibility on the charcoal plate.
        const extra = {"khaki":"#C8B887", "heather grey":"#BDC1C8"}
        const hue = vehiclePaint[part.colorKey] || extra[part.colorKey]
        if (!hue) return factValueInk(part.updatedAt, false)
        const ink = Qt.darker(hue, 1)
        return Qt.rgba(ink.r, ink.g, ink.b, isFreshEnough(part.updatedAt) ? 1 : 0.65)
    }
    function appearanceSubjectLabel(item) {
        if (item.identityConfirmed === true && String(item.name || "").trim()) return String(item.name)
        switch (item.subjectId) {
        case "suspect_a": return "嫌犯 A"
        case "suspect_b": return "嫌犯 B"
        case "suspect_c": return "嫌犯 C"
        case "suspect_single": return "嫌犯"
        default: return "未归属"
        }
    }
    readonly property var threatObj: status && status.threat && status.threat.label
                                      ? reportedFact(status.threat) : null
    readonly property var suspectsObj: status && status.suspects
        && ["identified", "multiple", "split"].indexOf(status.suspects.state) >= 0
        ? reportedFact(status.suspects) : null
    readonly property string locationKind: !locationObj ? "reported"
        : ["destination", "departure_location", "passed", "incident"].indexOf(locationObj.role) >= 0 ? locationObj.role
        : locationObj.source === "tracker" ? "tracker"
        : locationObj.source === "cctv" ? "cctv" : isVisualLost ? "last" : "reported"
    function locationTitle(shortLabel) {
        const titles = { destination: ["前往地点", "前往"], departure_location: ["离开地点", "离开"],
            passed: ["经过地点", "经过"], tracker: ["最后位置", "最后"],
            cctv: ["监控发现", "监控"], last: ["最后报告", "最后"], reported: ["报告位置", "位置"],
            incident: ["警情地点", "警情"] }
        return titles[locationKind][shortLabel ? 1 : 0]
    }
    readonly property string locationLabel: locationTitle(false)
    readonly property bool locationIsLastSeen: locationKind === "last"
    readonly property bool freshSensorLocation: locationObj !== null && isFreshEnough(locationObj.updatedAt)
        && (locationKind === "tracker" || locationKind === "cctv")
    readonly property color locationAccent: freshSensorLocation ? cTracker
        : locationIsLastSeen ? cInkSecondary : cInkMuted
    // Paint hues are lifted for legibility on the charcoal plate. They encode
    // the reported color family, not a sampled or guessed in-game RGB value.
    readonly property var vehiclePaint: ({
        "black": "#A6AAB2", "dark grey": "#A9ADB5", "grey": "#BDC1C8",
        "light grey": "#D9DCE1", "white": "#FAFAFA", "silver": "#D2D6DE",
        "dark silver": "#B2B9C6", "blue": "#83B9FF", "dark blue": "#8CA7EA",
        "light blue": "#9FD9F5", "green": "#90D595", "bright green": "#A3EB8B",
        "red": "#F28B86", "dark red": "#D69594", "bright red": "#FF9E8F",
        "orange": "#F2AD71", "dark orange": "#DCA478", "bright orange": "#FFC078",
        "yellow": "#E8D17A", "bright yellow": "#FAE78C", "gold": "#DFC384",
        "brown": "#C8A68A", "beige": "#DED0B5", "pink": "#F0A2C5", "purple": "#C6A7EB"
    })
    readonly property color mobilityInk: {
        if (!mobilityObj) return cInkSecondary
        const paint = vehiclePaint[mobilityObj.colorKey || ""]
        if (!paint) return factValueInk(mobilityObj.updatedAt, false)
        return isFreshEnough(mobilityObj.updatedAt) ? paint : Qt.tint(paint, Qt.rgba(0.05, 0.06, 0.08, 0.08))
    }
    function stageGlyph(stage) {
        switch (stage) {
        case "on_scene": return "▲"
        case "arriving": return "↘"
        case "en_route": return "→"
        case "dispatched": return "»"
        case "requested": return "↗"
        case "ordered": return "›"
        case "authorized": return "✓"
        case "expected": return "◷"
        case "withdrawing": return "↶"
        case "withdrawn": return "↶"
        case "unavailable": return "⊘"
        default: return "·"
        }
    }
    function stageLabel(item) {
        if (item.label) return String(item.label)
        const unit = item.unit || "支援"
        switch (item.stage) {
        case "requested": return "已请求" + unit
        case "ordered": return "已下令调派" + unit
        case "authorized": return "已批准" + unit
        case "dispatched": return unit + "已调派"
        case "en_route": return unit + "在途"
        case "arriving": return unit + "正在到场"
        case "on_scene": return unit + "已到场"
        case "expected": return "预计" + unit + "到场"
        case "withdrawing": return unit + "正在撤离"
        case "withdrawn": return unit + "已撤离"
        case "unavailable": return "无可用" + unit
        default: return unit
        }
    }
    readonly property var deploymentItems: {
        if (!status || !status.deployments) return []
        const ranks = { on_scene: 0, arriving: 1, en_route: 2, dispatched: 3,
                        authorized: 4, ordered: 5, requested: 6, expected: 7,
                        unavailable: 8, withdrawing: 9, withdrawn: 10 }
        return status.deployments.filter(function(item) {
            if (!item || !item.stage || !reportedFact(item)) return false
            return true
        }).slice().sort(function(a, b) {
            return (ranks[a.stage] === undefined ? 99 : ranks[a.stage])
                 - (ranks[b.stage] === undefined ? 99 : ranks[b.stage])
        }).slice(0, 2)
    }
    readonly property bool showDeploymentChip: deploymentItems.length > 0
    // A general identity report may refer to someone else. Keep its own age in
    // a quiet header badge; never drop it merely because one named row exists.
    readonly property bool identityInAppearanceHeader: suspectsObj !== null
        && suspectsObj.state === "identified" && appearanceItems.length > 0
    readonly property bool showSuspectsChip: suspectsObj !== null && !identityInAppearanceHeader
    readonly property bool threatConfirmed: threatObj !== null && threatObj.certainty === "confirmed"
    readonly property var majorEventObj: status && status.majorEvent && status.majorEvent.label
        && isFreshEnough(status.majorEvent.updatedAt, majorEventDurationSec) ? status.majorEvent : null
    readonly property bool hasAnyStatus: showStatus && hasVideoArea && (
        visualObj !== null || searchObj !== null || locationObj !== null
        || mobilityObj !== null || appearanceObj !== null || clothingRows.length > 0 || threatObj !== null
        || showSuspectsChip || showDeploymentChip)

    // --- Derived caption fields (never mutate status!) ---------------------
    readonly property bool captionVisible: {
        if (!showCaption || !hasVideoArea || !caption || caption.visible === false) return false
        const t = captionDisplayPlain
        return t.length > 0
    }
    readonly property bool captionProvisional: caption ? caption.provisional === true : false
    readonly property string captionStable: caption && caption.stableText ? String(caption.stableText) : ""
    readonly property string captionDraft:  caption && caption.provisionalText ? String(caption.provisionalText) : ""
    readonly property string captionFallback: caption && caption.text ? String(caption.text) : ""
    readonly property string captionDisplayPlain: (captionStable.length > 0 || captionDraft.length > 0)
                                                  ? (captionStable + captionDraft) : captionFallback
    readonly property string captionSourceText: (caption && caption.sourceText) ? String(caption.sourceText) : ""
    readonly property string captionSpeakerRole: {
        const role = caption ? String(caption.speakerRole || "").trim().toLowerCase() : ""
        if (["dispatcher","dispatch","central_dispatch","中央调度"].indexOf(role) >= 0) return "dispatcher"
        if (["officer","警员"].indexOf(role) >= 0) return "officer"
        if (role === "air_dispatch") return "air_dispatch"
        return ""
    }
    readonly property string captionSpeakerLabel: captionSpeakerRole === "dispatcher" ? "中央调度"
        : captionSpeakerRole === "officer" ? "警员" : captionSpeakerRole === "air_dispatch" ? "航空调度" : "警频"
    readonly property bool captionShowEnglish: showSourceText && captionSourceText.length > 0
    readonly property string captionIdentity: caption ? String(caption.identity || "") + "|" + captionDisplayPlain : ""
    FontMetrics {
        id: captionMetrics
        font.family: root.uiFont
        font.pixelSize: root.pxCaption
        font.weight: Font.DemiBold
    }
    // Wrap the actual translation into measured two-line pages. Keep a source
    // slice for every page, so no content is summarized or silently elided.
    function twoLinePages(text, maxWidth) {
        const chars = Array.from(text), lines = [], pages = []
        let start = 0, line = ""
        function finishPage(end) {
            // Balance a very short final line; keep punctuation with the
            // preceding characters and preserve all original source slices.
            if (lines.length === 2 && Array.from(lines[1]).length < 3
                && Array.from(lines[0]).length > 6 && chars.slice(start,end).indexOf("\n") < 0) {
                const joined = Array.from(lines.join("")), middle = Math.ceil(joined.length/2)
                lines[0] = joined.slice(0,middle).join("")
                lines[1] = joined.slice(middle).join("")
            }
            pages.push({ text: lines.join("\n"), source: chars.slice(start,end).join("") })
            lines.length = 0; start = end
        }
        for (let i = 0; i < chars.length; i++) {
            const ch = chars[i]
            if (ch === "\n") {
                lines.push(line); line = ""
                if (lines.length === 2) finishPage(i+1)
            } else {
                if (line.length > 0 && captionMetrics.advanceWidth(line+ch) > Math.max(32,maxWidth-2)) {
                    const previous = Array.from(line)
                    const keepTail = previous.length > 1 && /[，。！？、；：,.!?;:）】》」』]/.test(ch)
                    const tail = keepTail ? previous.pop() : ""
                    lines.push(keepTail ? previous.join("") : line); line = tail
                    if (lines.length === 2) finishPage(keepTail ? i-1 : i)
                }
                line += ch
            }
        }
        if (line.length > 0 || start < chars.length) lines.push(line)
        if (lines.length > 0) finishPage(chars.length)
        return pages.length > 0 ? pages : [{text:"",source:""}]
    }

    // Formatted rich text: pinned confirmed prefix in crisp ink, trailing draft in calmer ink
    readonly property string captionRichHtml: {
        if (captionProvisional && (captionStable.length > 0 || captionDraft.length > 0)) {
            const p = escapeHtml(captionStable)
            const d = escapeHtml(captionDraft)
            return "<font color=\"" + cInkPrimary + "\">" + p + "</font>"
                 + "<font color=\"" + cInkProvisional + "\">" + d + "</font>"
        }
        if (captionProvisional) {
            return "<font color=\"" + cInkProvisional + "\">" + escapeHtml(captionDisplayPlain) + "</font>"
        }
        return "<font color=\"" + cInkPrimary + "\">" + escapeHtml(captionDisplayPlain) + "</font>"
    }

    // Calm resting opacity when radio is silent (keeps status legible without hogging view)
    readonly property real statusRestingOpacity: captionVisible || majorEventObj !== null

                                                 ? 1.0 : 0.88

    // When GameSub is configured at "top" AND actively displaying, relocate the
    // police caption strip just above GTA's native subtitle band (76% H) so it
    // never collides with top-centered GameSub text.
    readonly property bool relocateCaptionAboveNative: gameSubActive && gameSubPosition === "top"
    readonly property bool captionOutsideStack: relocateCaptionAboveNative
    readonly property rect statusBounds: hasAnyStatus
        ? Qt.rect(videoRect.x + topLeftStack.x*hudScale, videoRect.y + topLeftStack.y*hudScale,
                  statusWrapper.width*hudScale, statusWrapper.height*hudScale)
        : Qt.rect(0, 0, 0, 0)

    // =======================================================================
    // Video Content Stage (strictly bounded to actual displayed video frame)
    // =======================================================================
    Item {
        id: videoFrame
        x: root.videoRect.x
        y: root.videoRect.y
        width: root.vW
        height: root.vH
        clip: true

        Item {
            id: videoStage
            width: root.designWidth
            height: root.designHeight
            scale: root.hudScale
            transformOrigin: Item.TopLeft
            readonly property real marginX: 42
            readonly property real marginY: 35 + (root.hudScale > 0 ? root.topInset/root.hudScale : 0)
            readonly property real statusMaxWidth: 468
            readonly property real captionMaxWidth: 680

            // -------------------------------------------------------------------
            // Top-Left Tactical Stack: Status Indicator + Ephemeral Event + Caption
            // -------------------------------------------------------------------
            Column {
                id: topLeftStack
                x: videoStage.marginX
                y: videoStage.marginY
                spacing: 8

                // ===============================================================
                // 1. STATUS INDICATOR CAPSULE (Confirmed Facts Only)
                // ===============================================================
                Item {
                    id: statusWrapper
                    objectName: "policeStatusCard"
                    width: statusCard.width
                    height: root.hasAnyStatus ? statusCard.height : 0
                    visible: opacity > 0.01
                    opacity: root.hasAnyStatus ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: root.dur(root.hasAnyStatus ? root.animEnterMs : root.animExitMs); easing.type: Easing.OutQuad } }

                    Rectangle {
                        id: statusCard
                        objectName: "policeStatusPanel"
                        // Veyra native D3D12 video-cutout integration (passive = never eats clicks)
                        readonly property bool videoCover: statusWrapper.visible && statusWrapper.opacity > 0.01
                        readonly property bool passiveVideoCover: true
                        readonly property real coverRadius: radius

                        readonly property int leftPadding: 14
                        readonly property int rightPadding: 10
                        width: Math.ceil(statusContent.width + leftPadding + rightPadding)
                        height: Math.ceil(statusContent.implicitHeight + 18)
                        radius: root.radiusPanel
                        color: root.cPlateBg
                        border.width: 0
                        clip: true

                        Behavior on width {
                            enabled: !root.reducedMotion
                            NumberAnimation { duration: root.dur(root.animEnterMs); easing.type: Easing.OutQuad }
                        }
                        Behavior on height {
                            enabled: !root.reducedMotion
                            NumberAnimation { duration: root.dur(root.animEnterMs); easing.type: Easing.OutQuad }
                        }

                        // Left state rail: solid for locked visual, dashed for lost/searching
                        // (Shape-encoded so status never relies on red/green colour alone)
                        Item {
                            id: stateRail
                            objectName: "policeStateRail"
                            anchors.left: parent.left
                            anchors.leftMargin: 1
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            anchors.topMargin: 8
                            anchors.bottomMargin: 8
                            width: 3
                            opacity: root.statusRestingOpacity
                            readonly property int dashCount: Math.max(1,Math.floor((height+5)/14))
                            readonly property real dashInset: (height-(dashCount*9+(dashCount-1)*5))/2

                            Rectangle {
                                anchors.fill: parent
                                visible: !root.visualRailDashed
                                border.width: root.wantedOutline ? 1 : 0
                                border.color: root.visualAccent
                                color: root.wantedOutline ? "transparent" : root.visualAccent
                                Behavior on color { ColorAnimation { duration: root.dur(root.animEnterMs) } }
                            }

                            Item {
                                anchors.fill: parent
                                visible: root.visualRailDashed
                                Repeater {
                                    model: stateRail.dashCount
                                    delegate: Rectangle {
                                        required property int index
                                        objectName: "policeStateDash"
                                        y: stateRail.dashInset + index*14
                                        width: stateRail.width
                                        height: 9
                                        radius: 1
                                        color: root.visualAccent
                                    }
                                }
                            }
                        }

                        Column {
                            id: statusContent
                            objectName: "policeStatusContent"
                            opacity: root.statusRestingOpacity
                            x: statusCard.leftPadding
                            y: 9
                            width: 330
                            spacing: 7

                            // --- ROW A: Primary Visual Status (First-Glance #1) ---
                            RowLayout {
                                id: headerRow
                                width: parent.width
                                spacing: 7
                                visible: root.visualObj !== null || root.searchObj !== null

                                // Crisp vector glyph drawn in Canvas (color-independent shape!)
                                Canvas {
                                    id: visualIcon
                                    Layout.preferredWidth: 18
                                    Layout.preferredHeight: 18
                                    Layout.alignment: Qt.AlignVCenter
                                    property string stateKey: root.visualIconState
                                    property color accentColor: root.visualAccent
                                    onStateKeyChanged: requestPaint()
                                    onAccentColorChanged: requestPaint()
                                    onPaint: {
                                        const ctx = getContext("2d")
                                        ctx.reset()
                                        const w = width, h = height
                                        const cx = w / 2, cy = h / 2
                                        ctx.strokeStyle = accentColor
                                        ctx.fillStyle = accentColor
                                        ctx.lineWidth = 1.75
                                        ctx.lineCap = "round"
                                        ctx.lineJoin = "round"

                                        if (stateKey === "reported") {
                                            ctx.strokeRect(2, 3, w - 4, h - 6)
                                            ctx.beginPath(); ctx.moveTo(5, 6); ctx.lineTo(w - 5, 6); ctx.stroke()
                                            ctx.beginPath(); ctx.moveTo(5, 10); ctx.lineTo(w - 7, 10); ctx.stroke()
                                        } else if (stateKey === "visual" || stateKey === "regained") {
                                            // Solid locked eye + corner reticle feel
                                            ctx.beginPath()
                                            ctx.moveTo(1.5, cy)
                                            ctx.quadraticCurveTo(cx, 2.2, w - 1.5, cy)
                                            ctx.quadraticCurveTo(cx, h - 2.2, 1.5, cy)
                                            ctx.stroke()
                                            ctx.beginPath()
                                            ctx.arc(cx, cy, 3.1, 0, Math.PI * 2)
                                            ctx.fill()
                                            if (stateKey === "regained") {
                                                ctx.lineWidth = 1.15
                                                ctx.beginPath()
                                                ctx.arc(cx, cy, 5.4, 0, Math.PI * 2)
                                                ctx.stroke()
                                            }
                                        } else if (stateKey === "lost") {
                                            // Hollow eye with unmistakable diagonal slash
                                            ctx.globalAlpha = 0.72
                                            ctx.beginPath()
                                            ctx.moveTo(2, cy)
                                            ctx.quadraticCurveTo(cx, 3, w - 2, cy)
                                            ctx.quadraticCurveTo(cx, h - 3, 2, cy)
                                            ctx.stroke()
                                            ctx.beginPath()
                                            ctx.arc(cx, cy, 2.3, 0, Math.PI * 2)
                                            ctx.stroke()
                                            ctx.globalAlpha = 1.0
                                            ctx.lineWidth = 2.0
                                            ctx.beginPath()
                                            ctx.moveTo(2.5, h - 2.5)
                                            ctx.lineTo(w - 2.5, 2.5)
                                            ctx.stroke()
                                        } else if (stateKey === "searching") {
                                            // Open sweeping search arc + center dot
                                            ctx.beginPath()
                                            ctx.arc(cx, cy, 6.2, -Math.PI * 0.75, Math.PI * 0.45)
                                            ctx.stroke()
                                            ctx.globalAlpha = 0.45
                                            ctx.beginPath()
                                            ctx.arc(cx, cy, 6.2, Math.PI * 0.65, Math.PI * 1.1)
                                            ctx.stroke()
                                            ctx.globalAlpha = 1.0
                                            ctx.beginPath()
                                            ctx.arc(cx, cy, 2.0, 0, Math.PI * 2)
                                            ctx.fill()
                                        } else if (stateKey === "suspected") {
                                            // Hollow rotated diamond with center dot
                                            ctx.beginPath()
                                            ctx.moveTo(cx, 2)
                                            ctx.lineTo(w - 2, cy)
                                            ctx.lineTo(cx, h - 2)
                                            ctx.lineTo(2, cy)
                                            ctx.closePath()
                                            ctx.stroke()
                                            ctx.beginPath()
                                            ctx.arc(cx, cy, 1.8, 0, Math.PI * 2)
                                            ctx.fill()
                                        } else {
                                            // Standdown: calm horizontal bar
                                            ctx.lineWidth = 2.2
                                            ctx.beginPath()
                                            ctx.moveTo(3, cy)
                                            ctx.lineTo(w - 3, cy)
                                            ctx.stroke()
                                        }
                                    }
                                }

                                Text {
                                    objectName: "policeVisualHeadline"
                                    Layout.alignment: Qt.AlignBaseline
                                    Layout.fillWidth: true
                                    text: root.headerLabel
                                    color: root.isStandDown ? root.cInkSecondary : root.cInkPrimary
                                    font.family: root.uiFont
                                    font.pixelSize: root.mergeSearch ? root.pxBody : root.pxHeadline
                                    font.weight: Font.Bold
                                    elide: Text.ElideRight
                                }

                                // Independent visual-state age tag
                                Text {
                                    objectName: "policeVisualAge"
                                    Layout.alignment: Qt.AlignBaseline
                                    visible: root.visualObj !== null
                                    text: root.visualObj ? root.formatAge(root.visualObj.updatedAt, false) : ""
                                    color: root.visualObj ? root.ageInk(root.visualObj.updatedAt) : root.cInkMuted
                                    font.family: root.monoFont
                                    font.pixelSize: root.pxMeta
                                    font.weight: Font.Medium
                                    Layout.preferredWidth: root.ageColumnWidth
                                    Layout.minimumWidth: root.ageColumnWidth
                                    Layout.maximumWidth: root.ageColumnWidth
                                    horizontalAlignment: Text.AlignRight
                                }
                            }

                            RowLayout {
                                objectName: "policeSearchDetail"
                                width: parent.width
                                visible: root.searchObj !== null && (!root.mergeSearch || !root.searchSharesClock)
                                spacing: 7
                                Text {
                                    Layout.fillWidth: true
                                    text: root.mergeSearch ? "搜索通报" : root.searchLabel
                                    color: root.cInkSecondary
                                    font.family: root.uiFont
                                    font.pixelSize: root.pxMeta
                                }
                                Text {
                                    objectName: "policeSearchAge"
                                    visible: true
                                    text: root.searchObj ? root.formatAge(root.searchObj.updatedAt, false) : ""
                                    color: root.searchObj ? root.ageInk(root.searchObj.updatedAt) : root.cInkMuted
                                    font.family: root.monoFont
                                    font.pixelSize: root.pxMeta
                                    Layout.preferredWidth: root.ageColumnWidth
                                    Layout.minimumWidth: root.ageColumnWidth
                                    Layout.maximumWidth: root.ageColumnWidth
                                    horizontalAlignment: Text.AlignRight
                                }
                            }

                            // Subtle divider between status/sensor layer and last-known facts
                            Rectangle {
                                width: parent.width
                                height: 1
                                color: root.cDivider
                                visible: root.visualObj !== null && !root.isStandDown
                            }

                            // --- ROW C: Last Confirmed Intel (Vehicle/Mode + Location/Source) ---
                            // Each fact tracks & displays its OWN independent age.
                            // When visual is lost, location label explicitly shifts to "最后报告"
                            // and dims naturally by age so stale facts never look freshly updated.
                            Column {
                                id: factsCol
                                width: parent.width
                                spacing: 5
                                visible: !root.isStandDown

                                // Structured Vehicle/Mode row
                                RowLayout {
                                    width: parent.width
                                    spacing: 7
                                    visible: !root.isStandDown

                                    Text {
                                        objectName: "policeMobilityLabel"
                                        Layout.alignment: Qt.AlignBaseline
                                        text: (root.mobilityObj && root.mobilityObj.mode === "foot") ? "移动" : "载具"
                                        color: root.cInkMuted
                                        font.family: root.uiFont
                                        font.pixelSize: root.pxMeta
                                        Layout.preferredWidth: root.labelColumnWidth
                                        Layout.minimumWidth: root.labelColumnWidth
                                        Layout.maximumWidth: root.labelColumnWidth
                                    }

                                    // Mode micro-glyph (car / foot / boat)
                                    Canvas {
                                        objectName: "policeMobilityGlyph"
                                        Layout.preferredWidth: root.glyphColumnWidth
                                        Layout.minimumWidth: root.glyphColumnWidth
                                        Layout.maximumWidth: root.glyphColumnWidth
                                        Layout.preferredHeight: 14
                                        Layout.alignment: Qt.AlignVCenter
                                        property string modeKey: root.mobilityObj ? (root.mobilityObj.mode || "car") : "car"
                                        onModeKeyChanged: requestPaint()
                                        onPaint: {
                                            const ctx = getContext("2d")
                                            ctx.reset()
                                            ctx.strokeStyle = root.cInkSecondary
                                            ctx.fillStyle = root.cInkSecondary
                                            ctx.lineWidth = 1.35
                                            ctx.lineCap = "round"
                                            ctx.lineJoin = "round"
                                            if (modeKey === "foot") {
                                                ctx.beginPath(); ctx.arc(7, 3.2, 1.8, 0, Math.PI * 2); ctx.fill()
                                                ctx.beginPath(); ctx.moveTo(7, 5.4); ctx.lineTo(6.2, 9.5); ctx.lineTo(4.2, 12.6); ctx.stroke()
                                                ctx.beginPath(); ctx.moveTo(6.5, 9.2); ctx.lineTo(9.5, 12.6); ctx.stroke()
                                                ctx.beginPath(); ctx.moveTo(4.5, 7.2); ctx.lineTo(9.5, 7.6); ctx.stroke()
                                            } else if (modeKey === "boat") {
                                                ctx.beginPath(); ctx.moveTo(2, 9.5); ctx.lineTo(12, 9.5); ctx.lineTo(10.4, 12); ctx.lineTo(3.6, 12); ctx.closePath(); ctx.stroke()
                                                ctx.beginPath(); ctx.moveTo(5, 9.5); ctx.lineTo(6.5, 5.5); ctx.lineTo(9.5, 9.5); ctx.stroke()
                                            } else {
                                                // Crisp sedan silhouette
                                                ctx.beginPath()
                                                ctx.moveTo(2, 9.5)
                                                ctx.lineTo(2, 7.2)
                                                ctx.lineTo(4.2, 4.4)
                                                ctx.lineTo(9.8, 4.4)
                                                ctx.lineTo(12, 7.2)
                                                ctx.lineTo(12, 9.5)
                                                ctx.closePath()
                                                ctx.stroke()
                                                ctx.beginPath(); ctx.arc(4.3, 10.6, 1.3, 0, Math.PI * 2); ctx.fill()
                                                ctx.beginPath(); ctx.arc(9.7, 10.6, 1.3, 0, Math.PI * 2); ctx.fill()
                                            }
                                        }
                                    }

                                    Text {
                                        text: root.mobilityLabel
                                        Accessible.name: root.mobilityLabel + (root.mobilityObj && root.mobilityObj.colorLabel
                                            ? "，" + root.mobilityObj.colorLabel : "")
                                        objectName: "policeMobilityValue"
                                        Layout.minimumWidth: 0
                                        Layout.alignment: Qt.AlignBaseline
                                        color: root.mobilityInk
                                        font.family: root.uiFont
                                        font.pixelSize: root.pxBody
                                        font.weight: Font.Normal
                                        elide: Text.ElideRight
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 2
                                        Layout.fillWidth: true
                                    }

                                    // Independent mobility age
                                    Text {
                                        objectName: "policeMobilityAge"
                                        Layout.alignment: Qt.AlignBaseline
                                        visible: root.mobilityObj !== null
                                        text: root.mobilityObj ? root.formatAge(root.mobilityObj.updatedAt, false) : ""
                                        color: root.mobilityObj ? root.ageInk(root.mobilityObj.updatedAt) : root.cInkMuted
                                        font.family: root.monoFont
                                        font.pixelSize: root.pxMeta
                                        Layout.preferredWidth: root.ageColumnWidth
                                        Layout.minimumWidth: root.ageColumnWidth
                                        Layout.maximumWidth: root.ageColumnWidth
                                        horizontalAlignment: Text.AlignRight
                                    }
                                }

                                // Structured Location + Direction + Source row
                                RowLayout {
                                    width: parent.width
                                    spacing: 7
                                    visible: root.locationObj !== null

                                    // Label dynamically clarifies "最后报告" when visual is lost!
                                    Text {
                                        objectName: "policeLocationLabel"
                                        Layout.alignment: Qt.AlignBaseline
                                        text: !root.locationObj ? "" : root.locationTitle(false)
                                        color: root.locationAccent
                                        font.family: root.uiFont
                                        font.pixelSize: root.pxMeta
                                        Layout.preferredWidth: root.labelColumnWidth
                                        Layout.minimumWidth: root.labelColumnWidth
                                        Layout.maximumWidth: root.labelColumnWidth
                                    }

                                    // Crisp location pin glyph (aligns column identically with vehicle row!)
                                    Canvas {
                                        objectName: "policeLocationGlyph"
                                        Layout.preferredWidth: root.glyphColumnWidth
                                        Layout.minimumWidth: root.glyphColumnWidth
                                        Layout.maximumWidth: root.glyphColumnWidth
                                        Layout.preferredHeight: 14
                                        Layout.alignment: Qt.AlignBaseline
                                        baselineOffset: 11
                                        property color pinInk: root.locationAccent
                                        onPinInkChanged: requestPaint()
                                        onPaint: {
                                            const ctx = getContext("2d")
                                            ctx.reset()
                                            ctx.strokeStyle = pinInk
                                            ctx.fillStyle = pinInk
                                            ctx.lineWidth = 1.35
                                            ctx.lineCap = "round"
                                            ctx.lineJoin = "round"
                                            ctx.beginPath()
                                            ctx.arc(7, 5.5, 3.3, Math.PI, 0, false)
                                            ctx.lineTo(7, 12.2)
                                            ctx.lineTo(3.7, 5.5)
                                            ctx.stroke()
                                            ctx.beginPath()
                                            ctx.arc(7, 5.5, 1.15, 0, Math.PI * 2)
                                            ctx.fill()
                                        }
                                    }

                                    // Place only; direction/heading stay in the source snapshot.
                                    Text {
                                        objectName: "policeLocationValue"
                                        Layout.minimumWidth: 0
                                        Layout.alignment: Qt.AlignBaseline
                                        Layout.fillWidth: true
                                        text: root.locationObj ? String(root.locationObj.place) : ""
                                        color: root.locationObj ? root.factValueInk(root.locationObj.updatedAt, root.locationIsLastSeen) : root.cInkPrimary
                                        font.family: root.uiFont
                                        font.pixelSize: root.pxBody
                                        font.weight: Font.Normal
                                        wrapMode: Text.Wrap
                                        elide: Text.ElideNone
                                    }

                                    // Show caller/visual sources; tracker stays in metadata only.
                                    Rectangle {
                                        visible: root.locationObj !== null && !!(root.locationObj.source)
                                                 && root.locationObj.source !== "tracker"
                                        Layout.alignment: Qt.AlignBaseline
                                        baselineOffset: srcRow.y + locationSourceText.y + locationSourceText.baselineOffset
                                        implicitWidth: srcRow.implicitWidth + 8
                                        implicitHeight: root.smallBadgeHeight
                                        radius: root.radiusBadge
                                        color: Qt.rgba(1,1,1,0.06)
                                        border.width: 1
                                        border.color: Qt.rgba(1,1,1,0.18)
                                        Row {
                                            id: srcRow
                                            anchors.centerIn: parent
                                            spacing: 3
                                            Text {
                                                text: {
                                                    const s = root.locationObj ? root.locationObj.source : ""
                                                    return s === "officer" ? "◎"
                                                         : s === "witness" ? "☏"
                                                         : s === "cctv"    ? "▣"
                                                         : s === "tracker" ? "◈" : ""
                                                }
                                                color: (root.locationObj && root.locationObj.source === "tracker")
                                                       ? root.cTracker : root.cInkSecondary
                                                font.pixelSize: Math.max(11, root.pxMeta - 1)
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                            Text {
                                                id: locationSourceText
                                                objectName: "policeLocationSourceLabel"
                                                text: root.locationObj
                                                      ? root.sourceLabel(root.locationObj.source)
                                                      : ""
                                                color: root.cInkSecondary
                                                font.family: root.uiFont
                                                font.pixelSize: Math.max(11, root.pxMeta - 1)
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                        }
                                    }

                                    // Independent location age (NEVER reset by air-support or tracker-without-coord!)
                                    Text {
                                        objectName: "policeLocationAge"
                                        Layout.alignment: Qt.AlignBaseline
                                        visible: root.locationObj !== null
                                        text: root.locationObj ? root.formatAge(root.locationObj.updatedAt, false) : ""
                                        color: root.locationObj ? root.ageInk(root.locationObj.updatedAt) : root.cInkMuted
                                        font.family: root.monoFont
                                        font.pixelSize: root.pxMeta
                                        Layout.preferredWidth: root.ageColumnWidth
                                        Layout.minimumWidth: root.ageColumnWidth
                                        Layout.maximumWidth: root.ageColumnWidth
                                        horizontalAlignment: Text.AlignRight
                                    }
                                }
                            }

                            Column {
                                objectName: "policeAppearanceSection"
                                width: parent.width
                                spacing: 4
                                visible: root.appearanceColumns.length > 0
                                RowLayout {
                                    width: parent.width
                                    visible: true
                                    spacing: 7
                                    Canvas {
                                        Layout.preferredWidth: 18; Layout.preferredHeight: 14
                                        Layout.minimumWidth: 18; Layout.maximumWidth: 18
                                        Layout.alignment: Qt.AlignVCenter
                                        onPaint: {
                                            const ctx = getContext("2d"); ctx.reset()
                                            ctx.translate(2,0)
                                            ctx.strokeStyle = root.cInkMuted; ctx.lineWidth = 1.2
                                            ctx.lineJoin = "round"; ctx.beginPath()
                                            ctx.moveTo(4, 2); ctx.lineTo(1, 5); ctx.lineTo(3, 7)
                                            ctx.lineTo(4, 6); ctx.lineTo(4, 12); ctx.lineTo(10, 12)
                                            ctx.lineTo(10, 6); ctx.lineTo(11, 7); ctx.lineTo(13, 5)
                                            ctx.lineTo(10, 2); ctx.quadraticCurveTo(7, 5, 4, 2); ctx.stroke()
                                        }
                                    }
                                    Text {
                                        Layout.alignment: Qt.AlignBaseline
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        objectName: "policeAppearanceHeading"
                                        text: "警方掌握的外观"
                                        color: root.cInkMuted
                                        font.family: root.uiFont; font.pixelSize: root.pxMeta
                                    }
                                    Rectangle {
                                        objectName: "policeIdentityBadge"
                                        Layout.alignment: Qt.AlignBaseline
                                        baselineOffset: identityText.y + identityText.baselineOffset
                                        visible: root.identityInAppearanceHeader
                                        implicitWidth: identityText.implicitWidth + 10
                                        implicitHeight: root.smallBadgeHeight
                                        radius: root.radiusBadge
                                        color: Qt.rgba(1,1,1,0.06)
                                        border.width: 1; border.color: root.cPlateStroke
                                        Text {
                                            id: identityText
                                            objectName: "policeIdentityLabel"
                                            anchors.centerIn: parent
                                            text: root.suspectsObj ? String(root.suspectsObj.label || "身份已确认")
                                                + " " + root.formatAge(root.suspectsObj.updatedAt, true) : ""
                                            color: root.cInkSecondary
                                            font.family: root.uiFont; font.pixelSize: Math.max(11, root.pxMeta - 1)
                                        }
                                    }
                                }
                                Grid {
                                    objectName: "policePeopleGrid"
                                    width: parent.width
                                    columns: Math.min(2, Math.max(1, root.appearanceColumns.length))
                                    columnSpacing: 16
                                    rowSpacing: 10
                                    Repeater {
                                        model: root.appearanceColumns
                                        delegate: Column {
                                            id: personAppearance
                                            required property var modelData
                                            objectName: "policeAppearanceRow"
                                            readonly property string subjectId: String(modelData.subjectId || "unattributed")
                                            readonly property real updatedAt: modelData.rows.length
                                                ? Math.min(...modelData.rows.map(r => r.updatedAt)) : Number(modelData.updatedAt)
                                            width: root.personColumnWidth
                                            spacing: 5
                                            RowLayout {
                                                width: parent.width
                                                spacing: 5
                                                Text {
                                                    objectName: "policeAppearanceSubject"
                                                    Layout.fillWidth: true
                                                    Layout.minimumWidth: 0
                                                    Layout.alignment: Qt.AlignBaseline
                                                    text: root.appearanceSubjectLabel(personAppearance.modelData)
                                                    textFormat: Text.PlainText
                                                    color: root.cInkSecondary
                                                    font.family: root.uiFont; font.pixelSize: root.pxMeta
                                                    font.weight: Font.DemiBold
                                                }
                                                Text {
                                                    objectName: "policeAppearanceAge"
                                                    visible: true
                                                    Layout.alignment: Qt.AlignBaseline
                                                    text: root.formatAge(personAppearance.updatedAt, false)
                                                    color: root.ageInk(personAppearance.updatedAt)
                                                    font.family: root.monoFont; font.pixelSize: root.pxMeta
                                                }
                                            }
                                            Text {
                                                objectName: "policeAppearanceDescription"
                                                width: parent.width
                                                visible: !personAppearance.modelData.rows.length && text.length > 0
                                                text: String(personAppearance.modelData.description || "")
                                                textFormat: Text.PlainText
                                                wrapMode: Text.Wrap
                                                color: root.factValueInk(personAppearance.updatedAt, false)
                                                font.family: root.uiFont; font.pixelSize: root.pxBody
                                            }
                                            // Legacy surface markings remain in metadata; this compact
                                            // clothing view intentionally omits them.
                                            Text { objectName: "policeAppearanceMarking"; visible: false; text: "" }
                                            Repeater {
                                                model: personAppearance.modelData.rows.length ? root.clothingAnatomy : []
                                                delegate: Item {
                                                    id: garment
                                                    required property string modelData
                                                    readonly property var part: personAppearance.modelData.rows.find(r => r.part === modelData) || null
                                                    objectName: "policeClothingRow"
                                                    readonly property string subjectId: personAppearance.subjectId
                                                    readonly property string partKey: modelData
                                                    width: personAppearance.width
                                                    height: root.clothingBandHeight(modelData)
                                                    Text {
                                                        id: garmentName
                                                        objectName: "policeClothingDescription"
                                                        anchors.top: parent.top
                                                        width: parent.width
                                                        visible: garment.part !== null
                                                        text: garment.part ? garment.part.description : ""
                                                        textFormat: Text.PlainText
                                                        wrapMode: Text.Wrap
                                                        horizontalAlignment: Text.AlignHCenter
                                                        color: garment.part ? root.clothingInk(garment.part) : root.cInkPrimary
                                                        font.family: root.uiFont; font.pixelSize: root.pxBody
                                                        Accessible.name: garment.part
                                                            ? garment.part.label + "：" + garment.part.colorLabel + garment.part.description
                                                              + "，" + root.formatAge(garment.part.updatedAt, false) : ""
                                                    }
                                                    Text {
                                                        objectName: "policeClothingAge"
                                                        anchors.top: garmentName.bottom
                                                        anchors.topMargin: 1
                                                        width: parent.width
                                                        visible: false
                                                        horizontalAlignment: Text.AlignHCenter
                                                        text: garment.part ? root.formatAge(garment.part.updatedAt, false) : ""
                                                        color: garment.part ? root.ageInk(garment.part.updatedAt) : root.cInkMuted
                                                        font.family: root.monoFont; font.pixelSize: root.pxMeta - 1
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // --- ROW D: On-Demand Contextual Chips (Suspects / Deployment) ---
                            Flow {
                                id: chipsFlow
                                width: parent.width
                                spacing: 6
                                visible: root.showSuspectsChip || root.showDeploymentChip || (root.threatObj !== null)

                                // General suspect chip (multiple / split / identified)
                                Rectangle {
                                    objectName: "policeSuspectsChip"
                                    visible: root.showSuspectsChip && root.suspectsObj !== null
                                    implicitWidth: susText.implicitWidth + 14
                                    implicitHeight: root.chipHeight
                                    radius: root.radiusBadge
                                    color: Qt.rgba(1,1,1,0.06)
                                    border.width: 1
                                    border.color: Qt.rgba(1,1,1,0.24)
                                    Text {
                                        id: susText
                                        anchors.centerIn: parent
                                        text: {
                                            if (!root.suspectsObj) return ""
                                            if (root.suspectsObj.label) return String(root.suspectsObj.label)
                                            switch (root.suspectsObj.state) {
                                            case "split":      return "⑂ 嫌犯分头行动"
                                            case "multiple":   return "◈ 多名嫌犯"
                                            case "identified": return "◈ 身份已确认"
                                            default:           return ""
                                            }
                                        }
                                        color: root.cInkSecondary
                                        font.family: root.uiFont
                                        font.pixelSize: root.pxMeta
                                        font.weight: Font.DemiBold
                                    }
                                }

                                Rectangle {
                                    objectName: "policeThreatChip"
                                    visible: root.threatObj !== null
                                    implicitWidth: threatText.implicitWidth + 12
                                    implicitHeight: root.chipHeight
                                    radius: root.radiusBadge
                                    color: root.threatConfirmed ? root.tintAlpha(root.wantedRed,0.20) : Qt.rgba(1,1,1,0.06)
                                    border.width: 1; border.color: root.threatConfirmed ? root.wantedRed : root.cPlateStroke
                                    Text {
                                        id: threatText
                                        anchors.centerIn: parent
                                        text: root.threatObj ? String(root.threatObj.label) : ""
                                        color: root.cInkSecondary
                                        font.weight: root.threatConfirmed ? Font.DemiBold : Font.Normal
                                        font.family: root.uiFont; font.pixelSize: root.pxMeta
                                    }
                                }
                                Repeater {
                                    model: root.deploymentItems
                                    delegate: Rectangle {
                                        id: depChip
                                        required property var modelData
                                        objectName: "policeDeploymentChip"
                                        readonly property string st: String(modelData.stage)
                                        readonly property bool urgent: st === "on_scene" || st === "arriving"
                                        readonly property bool fresh: root.isFreshEnough(modelData.updatedAt)
                                        readonly property bool mobilizing: st === "dispatched" || st === "en_route"
                                        readonly property bool inactive: st === "unavailable" || st === "withdrawn" || st === "withdrawing"
                                        implicitWidth: Math.min(chipsFlow.width, depRow.implicitWidth + 14)
                                        implicitHeight: root.chipHeight
                                        radius: root.radiusBadge
                                        color: urgent ? root.tintAlpha(root.wantedRed,fresh ? 0.18 : 0.09)
                                             : mobilizing ? Qt.rgba(1,1,1,0.06)
                                             : Qt.rgba(1,1,1,0.05)
                                        border.width: 1
                                        border.color: urgent ? root.tintAlpha(root.wantedRed,fresh ? 0.90 : 0.50)
                                            : mobilizing ? Qt.rgba(1,1,1,fresh ? 0.36 : 0.20) : root.cPlateStroke
                                        RowLayout {
                                            id: depRow
                                            anchors.centerIn: parent
                                            spacing: 5
                                            Text {
                                                Layout.alignment: Qt.AlignBaseline
                                                text: root.stageGlyph(depChip.st)
                                                color: depChip.urgent ? root.wantedRed
                                                    : depChip.mobilizing ? root.cInkSecondary : depChip.inactive ? root.cInkMuted : root.cInkSecondary
                                                font.family: root.uiFont; font.pixelSize: root.pxMeta; font.weight: Font.Bold
                                            }
                                            Text {
                                                objectName: "policeDeploymentLabel"
                                                Layout.alignment: Qt.AlignBaseline
                                                text: root.stageLabel(depChip.modelData)
                                                color: depChip.urgent ? root.cInkSecondary
                                                    : depChip.mobilizing ? root.cInkSecondary : depChip.inactive ? root.cInkMuted : root.cInkSecondary
                                                font.family: root.uiFont; font.pixelSize: root.pxMeta
                                                font.weight: depChip.urgent ? Font.DemiBold : Font.Medium
                                            }
                                            Text {
                                                Layout.alignment: Qt.AlignBaseline
                                                visible: true
                                                text: root.formatAge(depChip.modelData.updatedAt, true)
                                                color: root.ageInk(depChip.modelData.updatedAt)
                                                font.family: root.monoFont; font.pixelSize: Math.max(11, root.pxMeta - 1)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        Rectangle {
                            objectName: "policeStatusOutline"
                            anchors.fill: parent
                            radius: parent.radius
                            color: "transparent"
                            border.width: 1
                            border.color: root.cFrameStroke
                            z: 5
                        }

                    }
                }

                // ===============================================================
                // 2. TRANSIENT MAJOR-EVENT BANNER (Auto-clears, never squats HUD)
                // ===============================================================
                Item {
                    id: majorEventWrapper
                    objectName: "policeMajorEvent"
                    width: majorEventCard.width
                    height: root.majorEventObj !== null ? majorEventCard.height : 0
                    visible: opacity > 0.01
                    opacity: root.majorEventObj !== null ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: root.dur(root.majorEventObj !== null ? root.animEnterMs : root.animExitMs); easing.type: Easing.OutQuad } }

                    Rectangle {
                        id: majorEventCard
                        readonly property bool videoCover: majorEventWrapper.visible && majorEventWrapper.opacity > 0.01
                        readonly property bool passiveVideoCover: true
                        readonly property real coverRadius: radius

                        readonly property bool isRadioReport: root.majorEventObj !== null && root.majorEventObj.kind === "radio_report"
                        readonly property bool isCritical: root.majorEventObj !== null && root.majorEventObj.kind === "officer_down"
                        readonly property real remainFrac: root.majorEventObj !== null
                            ? Math.max(0, Math.min(1, 1 - root.ageSec(root.majorEventObj.updatedAt) / Math.max(1, root.majorEventDurationSec)))
                            : 0

                        width: Math.min(videoStage.statusMaxWidth,
                                        Math.max(statusCard.width > 0 ? statusCard.width : 240,
                                                 majorRow.implicitWidth + 24))
                        height: Math.ceil(majorRow.implicitHeight + 12)
                        radius: root.radiusPanel
                        color: isCritical ? root.cDangerBg : isRadioReport ? root.cPlateBg : root.cWarnBg
                        border.width: 1
                        border.color: isCritical ? root.wantedRed : isRadioReport ? root.cPlateStroke : root.cPlateStroke
                        clip: true

                        RowLayout {
                            id: majorRow
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 7

                            Text {
                                text: majorEventCard.isRadioReport ? "·" : "▲"
                                color: majorEventCard.isCritical ? root.wantedRed : root.cInkSecondary
                                font.pixelSize: root.pxBody
                                font.weight: Font.Bold
                            }

                            Text {
                                Layout.fillWidth: true
                                text: root.majorEventObj ? String(root.majorEventObj.label) : ""
                                color: root.cInkPrimary
                                font.family: root.uiFont
                                font.pixelSize: root.pxBody
                                font.weight: Font.Bold
                                elide: Text.ElideRight
                            }

                            Text {
                                visible: true
                                text: majorEventCard.isRadioReport ? "无线电通报" : "警情变更"
                                color: majorEventCard.isCritical ? root.cInkSecondary : root.cInkSecondary
                                font.family: root.uiFont
                                font.pixelSize: Math.max(11, root.pxMeta - 1)
                            }
                        }

                        // Calm draining bar (visual cue that this alert is temporary, zero flash)
                        Rectangle {
                            anchors.left: parent.left
                            anchors.bottom: parent.bottom
                            height: 2
                            width: parent.width * majorEventCard.remainFrac
                            color: majorEventCard.isCritical ? root.wantedRed : root.cInkSecondary
                            opacity: 0.85
                        }
                    }
                }

                // ===============================================================
                // 3. POLICE RADIO CAPTION STRIP (Default anchored below status)
                //    Left-aligned + width-stabilized for tentative fingerprint candidates.
                // ===============================================================
                Item {
                    id: topCaptionHost
                    objectName: "policeCaptionHost"
                    visible: !root.captionOutsideStack
                    width: captionBoxTop.width
                    height: (!root.captionOutsideStack && root.captionVisible) ? captionBoxTop.height : 0

                    PoliceCaptionPlate {
                        id: captionBoxTop
                        active: !root.captionOutsideStack && root.captionVisible
                        minWidth: statusCard.width > 0 ? statusCard.width : 260
                        maxWidth: videoStage.captionMaxWidth
                    }
                }
            }

            // -------------------------------------------------------------------
            // Fallback Caption Position ONLY when GameSub is explicitly at Top:
            // sits cleanly above GTA's native subtitle band (76% H), zero overlap.
            // -------------------------------------------------------------------
            PoliceCaptionPlate {
                id: captionBoxFallback
                objectName: "policeFallbackCaption"
                active: root.captionOutsideStack && root.captionVisible
                anchors.left: parent.left
                anchors.leftMargin: videoStage.marginX
                y: videoStage.height - Math.round(Math.max(videoStage.height * 0.255,
                    (root.hudScale > 0 ? root.bottomInset/root.hudScale : 0) + 20)) - height
                minWidth: statusCard.width > 0 ? statusCard.width : 260
                maxWidth: videoStage.captionMaxWidth
            }
        }
    }

    // =======================================================================
    // Reusable internal Police Radio Caption Plate (anti-jitter left-aligned)
    // =======================================================================
    component PoliceCaptionPlate: Item {
        id: plate
        objectName: "policeCaptionPlate"
        property bool active: false
        property real minWidth: 260
        property real maxWidth: 640
        property int pageIndex: 0
        readonly property real primaryWidth: Math.max(32, captionRow.width - badgeCol.width - captionRow.spacing)
        readonly property var pages: root.twoLinePages(root.captionDisplayPlain, primaryWidth)
        readonly property int currentPage: Math.min(pageIndex, pages.length-1)
        readonly property string pageText: pages[currentPage].text
        readonly property int pageIntervalMs: Math.max(1800, Math.ceil(pages[currentPage].source.length/5*1000+400))
        function schedulePage() {
            pageTimer.stop()
            if (active && !root.captionProvisional && currentPage < pages.length-1) pageTimer.start()
        }
        Timer {
            id: pageTimer
            interval: plate.pageIntervalMs
            onTriggered: { plate.pageIndex++; plate.schedulePage() }
        }
        Connections {
            target: root
            function onCaptionIdentityChanged() { plate.pageIndex = 0; plate.schedulePage() }
            function onCaptionProvisionalChanged() { plate.pageIndex = 0; plate.schedulePage() }
        }
        onPagesChanged: { pageIndex = 0; schedulePage() }

        // Hysteresis width: while a provisional utterance is growing, quantize
        // width upward in 48px steps and never thrash back and forth per token.
        property real latchedWidth: 0
        readonly property string badgeText: root.captionSpeakerLabel
        readonly property real badgeReserve: Math.ceil(speakerMetrics.advanceWidth("中央调度"))+24
        readonly property real captionInkTop: Math.max(0, zhText.baselineOffset + captionMetrics.tightBoundingRect(Array.from(plate.pageText)[0] || "国").y)
        FontMetrics { id: speakerMetrics; font.family: root.uiFont; font.pixelSize: Math.max(11,root.pxMeta-1); font.weight: Font.Bold }
        readonly property real textCapWidth: Math.max(120, maxWidth - badgeReserve - 24)
        readonly property real desiredWidth: {
            const w = Math.max(zhMeasure.implicitWidth,
                               root.captionShowEnglish ? enText.implicitWidth : 0)
                    + badgeReserve + 32
            return Math.min(maxWidth, Math.max(minWidth, w))
        }

        onDesiredWidthChanged: {
            if (!active) { latchedWidth = 0; return }
            if (root.captionProvisional) {
                const stepped = Math.min(maxWidth, Math.ceil(desiredWidth / 48) * 48)
                if (stepped > latchedWidth) latchedWidth = stepped
            } else {
                latchedWidth = desiredWidth
            }
        }
        onActiveChanged: {
            if (!active) latchedWidth = 0
            else latchedWidth = desiredWidth
            schedulePage()
        }

        width: Math.ceil(latchedWidth > 0 ? latchedWidth : desiredWidth)
        height: bgRect.height
        visible: opacity > 0.01
        opacity: active ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: root.dur(plate.active ? root.animEnterMs : root.animExitMs); easing.type: Easing.OutQuad } }

        // Hidden single-line metrics probe for smooth non-jittery width calculation
        Text {
            id: zhMeasure
            visible: false
            text: root.captionDisplayPlain
            font.family: root.uiFont
            font.pixelSize: root.pxCaption
            font.weight: Font.DemiBold
        }

        Rectangle {
            id: bgRect
            readonly property bool videoCover: plate.visible && plate.opacity > 0.01
            readonly property bool passiveVideoCover: true
            readonly property real coverRadius: radius

            width: plate.width
            height: Math.ceil(captionRow.implicitHeight + 16)
            radius: root.radiusPanel
            color: root.cCaptionBg
            border.width: 0
            clip: true

            Behavior on width {
                enabled: !root.reducedMotion
                NumberAnimation { duration: root.dur(root.animEnterMs); easing.type: Easing.OutQuad }
            }
            Behavior on height {
                enabled: !root.reducedMotion
                NumberAnimation { duration: root.dur(root.animEnterMs); easing.type: Easing.OutQuad }
            }

            // Left police-channel rail (cool steel-blue: distinct from GameSub pink & story white)
            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 3
                color: root.captionProvisional ? root.cRadioDraft : root.cRadioAccent
                Behavior on color { ColorAnimation { duration: root.dur(root.animEnterMs) } }
            }

            RowLayout {
                id: captionRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 11
                anchors.rightMargin: 12
                spacing: 9

                // Radio channel identity tag (clearly marks Police Radio vs NPC dialogue)
                Column {
                    id: badgeCol
                    Layout.preferredWidth: plate.badgeReserve
                    Layout.minimumWidth: plate.badgeReserve
                    Layout.maximumWidth: plate.badgeReserve
                    Layout.alignment: Qt.AlignTop
                    // Keep both badge left edges and the subtitle origin fixed.
                    // Each badge fits and centers its own icon/label content.
                    Layout.topMargin: plate.captionInkTop
                    spacing: 2

                    Rectangle {
                        id: channelBadge
                        objectName: "policeCaptionBadge"
                        width: speakerContent.width + 8
                        implicitHeight: Math.ceil(speakerContent.height + 8)
                        radius: root.radiusBadge
                        color: root.captionProvisional
                               ? Qt.rgba(0.72, 0.74, 0.78, 0.04)
                               : Qt.rgba(0.72, 0.74, 0.78, 0.07)
                        border.width: 1
                        border.color: root.cPlateStroke

                        Item {
                            id: speakerContent
                            objectName: "policeCaptionSpeakerContent"
                            anchors.centerIn: parent
                            width: 16 + captionBadgeLabel.implicitWidth
                            height: Math.max(12, captionBadgeLabel.inkHeight)

                            Canvas {
                                objectName: "policeCaptionSpeakerIcon"
                                x: 0
                                anchors.verticalCenter: parent.verticalCenter
                                width: 12; height: 12
                                property string speakerRole: root.captionSpeakerRole
                                onSpeakerRoleChanged: requestPaint()
                                onPaint: {
                                    const ctx = getContext("2d"); ctx.reset()
                                    ctx.strokeStyle = root.cRadioAccent; ctx.fillStyle = root.cRadioAccent
                                    ctx.lineWidth = 1.2; ctx.lineCap = "round"; ctx.lineJoin = "round"
                                    if (speakerRole === "dispatcher") {
                                        ctx.beginPath(); ctx.arc(6,5.5,4,Math.PI,0); ctx.stroke()
                                        ctx.strokeRect(1.5,5.5,1.5,3.5); ctx.strokeRect(9,5.5,1.5,3.5)
                                        ctx.beginPath(); ctx.moveTo(9.5,9); ctx.lineTo(7.5,10.5); ctx.lineTo(5.5,10.5); ctx.stroke()
                                    } else if (speakerRole === "officer") {
                                        ctx.strokeRect(3,4.5,6,6)
                                        ctx.beginPath(); ctx.moveTo(4,4.5); ctx.lineTo(4,1.5); ctx.stroke()
                                        ctx.beginPath(); ctx.moveTo(5,6.5); ctx.lineTo(7,6.5); ctx.stroke()
                                        ctx.fillRect(5,8.5,2,1)
                                    } else {
                                        ctx.fillRect(2,6,1.5,5); ctx.fillRect(5,1,1.5,10); ctx.fillRect(8,4,1.5,7)
                                    }
                                }
                            }

                            Text {
                                id: captionBadgeLabel
                                objectName: "policeCaptionBadgeLabel"
                                readonly property rect inkBounds: speakerMetrics.tightBoundingRect(text.split("\n")[0] || "国")
                                readonly property real inkHeight: inkBounds.height + Math.max(0,lineCount-1)*lineHeight
                                x: 16
                                y: (parent.height-inkHeight)/2 - baselineOffset - inkBounds.y
                                text: plate.badgeText
                                horizontalAlignment: Text.AlignLeft
                                lineHeightMode: Text.FixedHeight
                                lineHeight: Math.ceil(speakerMetrics.height)
                                color: root.captionProvisional ? root.cInkMuted : root.cInkSecondary
                                font.family: root.uiFont
                                font.pixelSize: Math.max(11, root.pxMeta - 1)
                                font.weight: Font.Bold
                            }
                        }
                    }

                    // Calm steady label during tentative match (no blinking cursor!)
                    Text {
                        visible: !root.captionProvisional && plate.pages.length > 1
                        anchors.horizontalCenter: channelBadge.horizontalCenter
                        text: (plate.currentPage+1) + "/" + plate.pages.length
                        color: root.cInkMuted
                        font.family: root.monoFont; font.pixelSize: 11
                    }

                    Text {
                        visible: root.captionProvisional
                        anchors.horizontalCenter: channelBadge.horizontalCenter
                        text: "暂定"
                        color: root.cInkMuted
                        font.family: root.uiFont
                        font.pixelSize: 11
                        font.weight: Font.Medium
                    }
                }

                // Left-anchored text block: confirmed prefix never moves horizontally!
                Column {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.alignment: Qt.AlignTop
                    spacing: 3

                    Text {
                        id: zhText
                        objectName: "policeCaptionPrimaryLine"
                        width: parent.width
                        textFormat: Text.StyledText
                        text: root.captionProvisional ? root.captionRichHtml : root.escapeHtml(plate.pageText)
                        color: root.cInkPrimary
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        height: Math.max(implicitHeight, plate.pages.length > 1 ? captionMetrics.height*2*1.24 : 0)
                        lineHeight: 1.24
                        font.family: root.uiFont
                        font.pixelSize: root.pxCaption
                        font.weight: root.captionProvisional ? Font.Medium : Font.DemiBold
                    }

                    // Optional English original (OFF by default; preserved at every scale)
                    Text {
                        id: enText
                        visible: root.captionShowEnglish
                        width: parent.width
                        text: root.captionSourceText
                        textFormat: Text.PlainText
                        color: root.cSourceText
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        lineHeight: 1.18
                        font.family: root.uiFont
                        font.pixelSize: root.pxSource
                        font.weight: Font.Normal
                    }
                }
            }
            Rectangle {
                objectName: "policeCaptionOutline"
                anchors.fill: parent
                radius: parent.radius
                color: "transparent"
                border.width: 1
                border.color: root.cFrameStroke
                z: 5
            }

        }
    }
}
