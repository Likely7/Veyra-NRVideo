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
    property real pixelRatio: Screen.devicePixelRatio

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
    property string position: "topLeft" // Legacy common position
    property string statusPosition: position
    property string radioPosition: position
    property var statusPlacement: null
    property var radioPlacement: null
    readonly property bool bottomRight: !statusPlacement && statusPosition === "bottomRight"
    readonly property bool statusAlignRight: statusPlacement
        ? statusPlacement.rightSide : bottomRight
    readonly property bool statusMirrored: statusPlacement
        ? statusAlignRight && statusPlacement.lowerHalf : bottomRight
    readonly property bool radioAlignRight: radioPlacement ? radioPlacement.rightSide
        : radioPosition === "bottomRight" || radioPosition === "belowWanted"
    readonly property bool radioAnchoredBelow: radioPlacement ? radioPlacement.lowerHalf
        : radioPosition === "bottomRight" || radioPosition === "aboveMinimap" || relocateCaptionAboveNative
    readonly property bool radioMirrored: radioAlignRight && radioAnchoredBelow
    property bool showSourceText: false     // Optional English original, OFF by default
    property real factExpireSec: 45         // Brightness threshold; backend facts remain intact
    property real statusIdleTimeoutSec: 30 // Entire detail card exits after no fact updates
    property real majorEventDurationSec: 6.5
    property real deploymentDurationSec: 20 // Minimum display lifetime; matching subtitles may extend it.
    property real deploymentCaptionTailSec: 5
    property var deploymentHoldUntil: ({})

    // A long subtitle for this exact audio may outlast the minimum display time.
    // Keep only active unit/timestamp keys; unrelated speech cannot renew them.
    function updateDeploymentHolds() {
        const next = {}, previous = deploymentHoldUntil
        const audioIds = (captionInputs || []).filter(c => c && c.visible !== false && c.provisional !== true)
            .map(c => String(c.audioId || "")).filter(id => id.length > 0)
        for (const item of (status && status.deployments || [])) {
            if (!item || item.updatedAt === undefined) continue
            const key = item.unit + ":" + item.updatedAt
            let until = Math.max(Number(item.updatedAt) + deploymentDurationSec, Number(previous[key] || 0))
            if (audioIds.indexOf(item.assetId) >= 0)
                until = Math.max(until, currentTimeSec + deploymentCaptionTailSec)
            if (until >= currentTimeSec) next[key] = until
        }
        if (JSON.stringify(previous) !== JSON.stringify(next)) deploymentHoldUntil = next
    }
    onStatusChanged: {
        updateDeploymentHolds()
        syncCaptionClock()
        if (status && Object.keys(status).length) {
            refreshStatusPresentation()
            Qt.callLater(synchronizeSupport)
        } else synchronizeSupport()
    }
    onCaptionChanged: { updateDeploymentHolds(); syncCaptionClock() }
    onCaptionsChanged: updateDeploymentHolds()
    onCurrentTimeSecChanged: { updateDeploymentHolds(); refreshStatusPresentation() }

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
    //     audioId: string,           // confirmed asset; extends its own support status
    //     updatedAt: real
    //   }
    property var caption: null
    // Optional concurrent records; null retains the original single-caption API.
    // Identity belongs to an utterance, never to its dispatcher/officer role.
    property var captions: null
    readonly property var captionInputs: captions !== null ? captions : caption ? [caption] : []
    readonly property var visibleCaptionInputs: {
        const seen = {}, values = []
        for (const value of captionInputs) {
            if (!captionIsVisible(value)) continue
            const key = captionKey(value)
            if (seen[key]) continue
            seen[key] = true
            values.push(value)
        }
        // The worker sends newest first. Demo inputs can also supply a clock.
        if (values.every(v => typeof v.updatedAt === "number" && isFinite(v.updatedAt)))
            values.sort((a,b) => b.updatedAt-a.updatedAt)
        return values.slice(0,3)
    }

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
    //     deployments: [ { unit, stage, label, assetId, updatedAt } ],
    //     majorEvent: { kind, label, updatedAt }
    //   }
    property var status: null
    // The input snapshot stays public and unchanged. Only the presentation
    // retains its previous facts while moving out of the picture.
    property var displayedStatus: null
    property string displayedStatusSignature: ""
    property real retainedStatusTime: 0
    readonly property real displayTimeSec: statusPresence.exiting ? retainedStatusTime : currentTimeSec
    property bool presentationReady: false
    onDisplayedStatusChanged: { prepareGeometry(); Qt.callLater(arrangeStatusContent) }
    // A native HUD window may not have received a frame yet. Column positions
    // must be measured before the reveal, rather than waiting for render polish.
    function arrangeStatusContent() {
        function arrange(item) {
            for (const child of item.children) arrange(child)
            if (typeof item.forceLayout === "function") item.forceLayout()
        }
        arrange(statusContent)
    }
    onHasAnyStatusChanged: refreshStatusPresentation()
    function inputFact(value) {
        return value && value.updatedAt !== undefined && value.updatedAt !== null
            && !isNaN(value.updatedAt) && currentTimeSec >= Number(value.updatedAt)
    }
    function inputPeople(value) {
        if (!value) return []
        const people = (value.appearances || []).slice()
        if (people.length < 2 && value.appearance
            && !people.some(p => p.subjectId === value.appearance.subjectId)) people.push(value.appearance)
        return people
    }
    function latestStatusUpdate(value) {
        if (!value) return -1
        let latest = -1
        function include(fact) {
            if (!fact) return
            for (const key of Object.keys(fact)) {
                if (key !== "updatedAt" && !key.endsWith("UpdatedAt")) continue
                const stamp = fact[key]
                if (stamp !== undefined && stamp !== null && !isNaN(stamp)
                    && Number(stamp) >= 0 && Number(stamp) <= currentTimeSec)
                    latest = Math.max(latest,Number(stamp))
            }
        }
        for (const key of ["visual","search","wantedStyle","threat","mobility","displayLocation","location",
                           "knownLocation","deploymentLocation","action","intelligenceUpdate"])
            include(value[key])
        const people = inputPeople(value)
        for (const person of people) if (person.subjectId !== "suspect_c") include(person)
        for (const person of value.clothing || []) {
            if (person.subjectId === "suspect_c") continue
            for (const key of ["headgear","top","bottom","fullBody"]) include((person.parts || {})[key])
        }
        for (const item of value.deployments || []) if (visibleSupportUnit(item) && item.stage !== "reported") include(item)
        for (const item of value.deploymentPlans || []) if (visibleSupportUnit(item) && item.stage !== "reported") include(item)
        return latest
    }
    function inputStatusVisible(value) {
        if (!showStatus || !hasVideoArea || !value) return false
        const latest = latestStatusUpdate(value)
        if (latest < 0 || currentTimeSec-latest >= statusIdleTimeoutSec) return false
        if (inputFact(value.visual) && value.visual.state || inputFact(value.search) && value.search.state
            || inputFact(value.wantedStyle) || inputFact(value.threat) && value.threat.label
            || inputFact(value.mobility) && (value.mobility.description || value.mobility.mode)
            || locationForDisplay(value) !== null) return true
        const people = inputPeople(value)
        if (people.some(p => inputFact(p) && (p.description || p.marking || p.known === true
            || p.identityConfirmed === true))) return true
        if ((value.clothing || []).some(p => p.subjectId !== "suspect_c"
            && ["headgear","top","bottom","fullBody"].some(k => inputFact((p.parts || {})[k]) && p.parts[k].description))) return true
        return settledDeployments.some(item => availableDeploymentItems.some(current => current.unit === item.unit))
    }
    function refreshStatusPresentation() {
        if (!presentationReady) return
        if (!status || !Object.keys(status).length) {
            // An explicit state reset retires both panels immediately. A
            // nonempty snapshot that idles out still uses the normal exit.
            if (displayedStatus === null && !statusPresence.active && !statusPresence.shown
                && !majorPresence.active && !majorPresence.shown) return
            statusPresence.active = false
            majorPresence.active = false
            if (statusPresence.shown) statusPresence.dismiss()
            if (majorPresence.shown) majorPresence.dismiss()
            displayedStatus = null; retainedDeploymentItems = []
            factRevisions = ({}); textColors = ({})
            return
        }
        // Input handlers may run before dependent bindings have refreshed.
        const incoming = inputStatusVisible(status), event = showStatus ? supportNotice : null
        if (incoming) {
            retainedStatusTime = currentTimeSec
            const nextRetained = settledDeployments.filter(item => availableDeploymentItems.some(current => current.unit === item.unit))
            if (JSON.stringify(retainedDeploymentItems) !== JSON.stringify(nextRetained))
                retainedDeploymentItems = nextRetained
            const nextSig = status ? JSON.stringify(status) : ""
            if (displayedStatus === null || nextSig !== displayedStatusSignature) {
                displayedStatusSignature = nextSig
                displayedStatus = status
            }
        }
        else if (!status && !statusPresence.shown && displayedStatus !== null) {
            displayedStatusSignature = ""
            displayedStatus = null; factRevisions = ({}); textColors = ({})
        }
        statusPresence.active = incoming
        if (event) majorPresence.content = event
        majorPresence.active = event !== null
    }
    readonly property bool hasContent: statusPresence.shown || majorPresence.shown || supportTransitionActive
        || captionBoxTop.shown
    readonly property int sideEnterMs: 360
    readonly property int sideExitMs: 300
    // Keep the side safety edge fixed: dot -> vertical line -> panel.
    // Layout uses the full dimensions; only the visible frame unfolds.
    function revealHeight(fullHeight, progress) {
        const seed = Math.min(2,fullHeight)
        const t = Math.max(0,Math.min(1,(progress-0.14)/0.22))
        return seed+(fullHeight-seed)*(1-Math.pow(1-t,3))
    }
    function revealWidth(fullWidth, progress) {
        const seed = Math.min(2,fullWidth)
        const t = Math.max(0,Math.min(1,(progress-0.36)/0.64))
        const ease = t < 0.5 ? 4*t*t*t : 1-Math.pow(-2*t+2,3)/2
        return seed+(fullWidth-seed)*ease
    }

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
    readonly property int pxCaption: 16
    readonly property int pxSource: 14
    // Shared grid: label, optional glyph, value and a right-aligned age column.
    readonly property int labelColumnWidth: 60
    readonly property int glyphColumnWidth: 14
    readonly property int factGap: 7
    readonly property real chipHeight: Math.ceil(metaMetrics.height) + 6
    readonly property real smallBadgeHeight: Math.ceil(smallMetaMetrics.height) + 4
    // Reserve the full seconds/minutes range before the first clock tick.
    readonly property real ageColumnWidth: Math.ceil(ageMetrics.advanceWidth("999分钟前"))
    readonly property real chipAgeColumnWidth: Math.ceil(Math.max(ageMetrics.advanceWidth("59秒前"), ageMetrics.advanceWidth("1分钟前")))
    FontMetrics { id: metaMetrics; font.family: root.uiFont; font.pixelSize: root.pxMeta; font.weight: Font.Medium }
    FontMetrics { id: supportMetrics; font.family: root.uiFont; font.pixelSize: root.pxMeta; font.weight: Font.Medium }
    FontMetrics { id: smallMetaMetrics; font.family: root.uiFont; font.pixelSize: Math.max(11,root.pxMeta-1); font.weight: Font.Medium }
    FontMetrics { id: ageMetrics; font.family: root.uiFont; font.pixelSize: root.pxMeta; font.weight: Font.Medium }

    FontLoader { id: policeChineseFont; source: "fonts/SourceHanSansSC-Medium.otf" }
    FontLoader { id: policeEnglishFont; source: "fonts/RobotoCondensed-Medium.ttf" }
    readonly property string uiFont: policeChineseFont.status === FontLoader.Ready ? policeChineseFont.name
        : Qt.platform.os === "osx" ? "PingFang SC" : Qt.platform.os === "windows" ? "Microsoft YaHei UI" : "Noto Sans SC"
    // Qt on Windows can report the broader Roboto family for the same file.
    // Select the condensed family explicitly after the Medium face is loaded.
    readonly property string englishFont: policeEnglishFont.status === FontLoader.Ready ? "Roboto Condensed"
        : "sans-serif"
    function captionFont(text) {
        return /[\u3400-\u9fff\uf900-\ufaff\u{20000}-\u{323af}]/u.test(text) ? uiFont : englishFont
    }
    onUiFontChanged: Qt.callLater(arrangeStatusContent)

    component HudText: Text {
        font.family: root.uiFont
        font.weight: Font.Medium
        // Rasterize curves at the final video-scaled pixel size. Avoid scaling
        // cached glyph bitmaps or filtering small distance-field glyphs.
        renderType: Text.CurveRendering
    }

    // Keep layout on the 1080p design grid, but paint each glyph and the
    // panel outline at its displayed size. Canvas applies the window DPR.
    component HudCanvas: Item {
        id: artwork
        signal paint(var painter)
        readonly property real rasterScale: Math.max(1,root.hudScale)
        readonly property real pixelRatio: root.pixelRatio
        function requestPaint() { raster.requestPaint() }
        Canvas {
            id: raster
            objectName: "policeHudRaster"
            width: Math.ceil(artwork.width*artwork.rasterScale)
            height: Math.ceil(artwork.height*artwork.rasterScale)
            antialiasing: artwork.antialiasing
            transform: Scale {
                xScale: raster.width > 0 ? artwork.width/raster.width : 1
                yScale: raster.height > 0 ? artwork.height/raster.height : 1
            }
            onPaint: {
                if (artwork.width<=0 || artwork.height<=0) return
                const ctx=getContext("2d")
                ctx.reset()
                ctx.clearRect(0,0,width,height)
                ctx.scale(width/artwork.width,height/artwork.height)
                artwork.paint(ctx)
            }
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onRasterScaleChanged: requestPaint()
        onPixelRatioChanged: requestPaint()
    }

    function dur(ms) { return reducedMotion ? 0 : ms }
    readonly property int radiusPanel: 2
    readonly property int statusCornerRadius: 16
    readonly property int captionCornerRadius: 2
    readonly property int statusOutlineWidth: 2
    readonly property int radiusBadge: 1
    readonly property int animEnterMs: 150
    readonly property int animExitMs: 200
    readonly property int layoutDurationMs: 240
    // Existing 1080p gameplay frames place the minimap between x=32 and x=332.
    readonly property real nativeMinimapWidth: 300
    readonly property int statusHorizontalPadding: 14
    property real statusMinWidth: 260
    property real statusMaxWidth: nativeMinimapWidth
    readonly property real captionMinWidth: Math.min(nativeMinimapWidth,captionWidthLimit)
    property real captionMaxWidth: 500
    property real statusMaxHeight: 520
    // Align with the native minimap's left edge in the 1080p game canvas.
    readonly property real hudLeftMargin: 32
    // Reserve the native health/stamina/focus stack even when its bars are hidden.
    readonly property real hudTopMargin: 140
    // Leave the lower-right native interaction prompts a clear bottom band.
    readonly property real hudBottomMargin: 108
    readonly property real detachedCardBottomMargin: 76
    // The native minimap begins about 196 design pixels above the bottom.
    readonly property real aboveMinimapMargin: 212
    // Leaves room for the stars, indicators and optional ammunition readout.
    readonly property real belowWantedOffset: 204
    readonly property real statusWidthLimit: Math.max(0, Math.min(nativeMinimapWidth,statusMaxWidth, designWidth-2*hudLeftMargin))
    readonly property real captionWidthLimit: Math.max(0, Math.min(captionMaxWidth, designWidth-2*hudLeftMargin))
    readonly property real statusHeightLimit: statusPlacement
        ? Math.min(statusMaxHeight, 1080/statusPlacement.scale-48)
        : Math.max(0, Math.min(statusMaxHeight,
        designHeight*0.74-hudTopMargin-(hudScale > 0 ? topInset/hudScale : 0)))
    FontMetrics { id: headlineMetrics; font.family: root.uiFont; font.pixelSize: root.pxHeadline; font.weight: Font.Medium }
    function chipMeasure(label) { return metaMetrics.advanceWidth(label) + chipAgeColumnWidth + 38 }
    // These are upper bounds. Short reports use a compact card; long values
    // scroll inside the bounded column instead of extending into the picture.
    readonly property real desiredStatusWidth: {
        const values = [0], factColumns = labelColumnWidth+glyphColumnWidth+3*factGap
        if (visualObj || searchObj || wantedStyleObj)
            values.push(headlineMetrics.advanceWidth(headerLabel)+14+2*Math.max(18,
                primaryStatusUpdatedAt >= 0 ? ageMetrics.advanceWidth(formatAge(primaryStatusUpdatedAt,false)) : 0))
        if (mobilityObj) values.push(factColumns+clothingMetrics.advanceWidth(mobilityLabel))
        if (locationObj) {
            values.push(factColumns+clothingMetrics.advanceWidth(locationObj.place))
        }
        if (appearanceColumns.length || threatObj) {
            values.push(metaMetrics.advanceWidth("警方掌握的外观")+14+2*Math.max(18,
                (threatObj ? metaMetrics.advanceWidth(threatObj.label)+12 : 0)
                +(identityInAppearanceHeader ? smallMetaMetrics.advanceWidth("身份已确认")+17 : 0)))
            if (appearanceColumns.length) {
                const widths = appearanceColumns.map(person => Math.max(
                    metaMetrics.advanceWidth(appearanceSubjectLabel(person)),
                    ...(person.rows.length ? person.rows.map(row => clothingMetrics.advanceWidth(row.description))
                        : [clothingMetrics.advanceWidth(appearanceText(person))])
                ))
                values.push(Math.max(...widths)*Math.min(2,widths.length)+(widths.length > 1 ? 24 : 0))
            }
        }
        if (deploymentItems.length) {
            const columns = Math.min(2,deploymentItems.length)
            values.push(columns*deploymentChipNaturalWidth+(columns-1)*6)
        }
        return Math.ceil(Math.min(statusWidthLimit,Math.max(Math.min(statusMinWidth,statusWidthLimit),Math.max(...values)+2*statusHorizontalPadding)))
    }


    // One frame clock for all geometry. Keep fractional positions through
    // intermediate frames so scaled HUDs do not jump between whole pixels.
    // Retargeting preserves velocity; idle HUDs do not run a frame callback.
    property var motionScalars: []
    property bool geometryHolding: false
    property var previousStructure: []
    readonly property bool layoutAnimating: motionClock.running
    function structureKeys(value) {
        if (!value) return []
        const keys = ["visual", "search", "mobility", "location", "threat", "majorEvent"]
            .filter(key => !!value[key])
        for (const p of (value.clothing || [])) {
            keys.push("person:" + p.subjectId)
            for (const part of Object.keys(p.parts || {})) keys.push("clothing:"+p.subjectId+":"+part)
        }
        for (const p of (value.appearances || [])) keys.push("person:" + p.subjectId)
        for (const d of (value.deployments || [])) keys.push("unit:" + d.unit)
        return keys
    }
    function prepareGeometry() {
        const next = structureKeys(displayedStatus)
        const removed = previousStructure.some(key => next.indexOf(key) < 0)
        const added = next.some(key => previousStructure.indexOf(key) < 0)
        previousStructure = next
        if (removed && !reducedMotion) holdGeometry()
        else if (added || reducedMotion) { contractionDelay.stop(); geometryHolding = false }
    }
    function holdGeometry() {
        if (reducedMotion) return
        geometryHolding = true
        contractionDelay.restart()
    }
    Timer {
        id: contractionDelay; interval: 50
        onTriggered: { root.geometryHolding = false; motionClock.running = true }
    }
    FrameAnimation {
        id: motionClock
        running: false
        onTriggered: {
            let moving = false
            const dt = Math.min(frameTime, 0.05)
            for (const scalar of root.motionScalars) moving = scalar.step(dt) || moving
            running = moving
        }
    }
    component DampedScalar: QtObject {
        id: scalar
        property real target: 0
        property real value: 0
        property real velocity: 0
        property real omega: 28
        property bool ready: false
        property bool frozen: false
        property bool settleHidden: false
        property bool deferred: root.geometryHolding
        readonly property bool animating: !frozen && (Math.abs(target-value) > 0.01 || Math.abs(velocity) > 0.1)
        function snap() { value = target; velocity = 0 }
        function wake() {
            if (!ready) return
            if (root.reducedMotion || settleHidden) snap()
            else motionClock.running = true
        }
        function step(dt) {
            if (frozen || !ready) return false
            if (root.reducedMotion) { snap(); return false }
            if (!animating) return false
            if (deferred) return true
            const diff = value-target, c = velocity+omega*diff, decay = Math.exp(-omega*dt)
            value = target+(diff+c*dt)*decay
            velocity = (velocity-omega*c*dt)*decay
            if (Math.abs(value-target) < 0.01 && Math.abs(velocity) < 0.1) snap()
            return animating
        }
        onTargetChanged: wake()
        onFrozenChanged: wake()
        onSettleHiddenChanged: wake()
        onDeferredChanged: wake()
        Component.onCompleted: { snap(); ready = true; root.motionScalars = root.motionScalars.concat([scalar]) }
        Component.onDestruction: root.motionScalars = root.motionScalars.filter(item => item !== scalar)
        property Connections accessibility: Connections {
            target: root
            function onReducedMotionChanged() { scalar.wake() }
        }
    }
    // Reverse row positions, not glyphs. Positioners retain their normal size
    // calculations and each moving fact keeps its own existing animator.
    component MirrorStatusRow: Translate {
        required property Item item
        y: root.statusMirrored && item.parent ? item.parent.height - 2*item.y - item.height : 0
    }
    component LayoutShift: Translate {
        id: layoutShift
        required property Item item
        property real lift: 0
        property bool frozen: false
        property bool mirrorVertical: false
        property DampedScalar position: DampedScalar {
            target: layoutShift.item.y; frozen: layoutShift.frozen
            settleHidden: !layoutShift.frozen && layoutShift.item.opacity < 0.01
        }
        property DampedScalar horizontal: DampedScalar { target: layoutShift.item.x; frozen: layoutShift.frozen }
        x: horizontal.value-item.x
        y: (mirrorVertical ? -1 : 1)*(position.value-item.y+lift)
    }
    component SidePresence: QtObject {
        id: side
        property bool active: false
        property bool shown: false
        property bool ready: false
        property real progress: 0
        property var content: null
        property bool revealReady: true
        property bool preparing: false
        readonly property bool entering: shown && active && progress < 1
        readonly property bool exiting: shown && !active
        signal preparingEntry()
        signal retired()
        function enterWhenReady() {
            if (!ready || !active || !shown || !revealReady || preparing || root.reducedMotion || motion.running) return
            motion.to = 1; motion.duration = Math.round(root.sideEnterMs*(1-progress))
            motion.easing.type = Easing.Linear; motion.start()
        }
        function refresh() {
            if (!ready) return
            motion.stop()
            if (root.reducedMotion) {
                progress = active ? 1 : 0; shown = active
                if (!active) { content = null; retired() }
            } else if (active) {
                if (!shown) {
                    preparing = true; shown = true; progress = 0
                    preparingEntry(); preparing = false
                }
                enterWhenReady()
            } else if (shown) {
                motion.to = 0; motion.duration = Math.round(root.sideExitMs*progress)
                motion.easing.type = Easing.Linear; motion.start()
            } else { content = null; retired() }
        }
        function dismiss() {
            motion.stop()
            progress = 0; shown = false; content = null
            retired()
        }
        property NumberAnimation motion: NumberAnimation {
            target: side; property: "progress"
            onFinished: if (!side.active) { side.shown = false; side.content = null; side.retired() }
        }
        onActiveChanged: Qt.callLater(refresh)
        onRevealReadyChanged: enterWhenReady()
        Component.onCompleted: { ready = true; refresh() }
        property Connections accessibility: Connections {
            target: root
            function onReducedMotionChanged() { side.refresh() }
        }
    }

    // Presentation-only retention: facts remain unchanged in the public status
    // snapshot. An exiting view keeps its last content for exactly its fade.
    component FactPresence: QtObject {
        id: presence
        property var source: null
        property var content: null
        readonly property bool active: !!source
        property bool shown: false
        property bool ready: false
        property bool wasActive: false
        property real level: 0
        property real lift: 0
        property int enterDelay: 35
        property bool revealReady: true
        property bool delayElapsed: false
        function revealWhenReady() {
            if (!active || !delayElapsed || !revealReady) return
            fade.to = 1; fade.duration = 140; fade.easing.type = Easing.OutCubic; fade.start()
            shift.to = 0; shift.duration = 140; shift.start()
            delayElapsed = false
        }
        function refresh() {
            if (!ready) return
            if (active) content = source
            if (active === wasActive) return
            wasActive = active
            entrance.stop(); fade.stop(); shift.stop()
            if (root.reducedMotion) {
                shown = active; level = active ? 1 : 0; lift = 0
                if (!active) content = null
                return
            }
            if (active) {
                if (!shown) { level = 0; lift = 4 }
                shown = true
                delayElapsed = false
                entrance.start()
            } else {
                fade.to = 0; fade.duration = 90; fade.easing.type = Easing.OutQuad; fade.start()
                shift.to = -2; shift.duration = 90; shift.start()
            }
        }
        property Timer entrance: Timer {
            interval: presence.enterDelay
            onTriggered: { presence.delayElapsed = true; presence.revealWhenReady() }
        }
        property NumberAnimation fade: NumberAnimation {
            target: presence; property: "level"
            onFinished: if (!presence.active) { presence.shown = false; presence.content = null }
        }
        property NumberAnimation shift: NumberAnimation {
            target: presence; property: "lift"; easing.type: Easing.OutCubic
        }
        onSourceChanged: refresh()
        onActiveChanged: refresh()
        onRevealReadyChanged: revealWhenReady()
        Component.onCompleted: { ready = true; refresh() }
        property Connections accessibility: Connections {
            target: root
            function onReducedMotionChanged() {
                if (!root.reducedMotion) return
                entrance.stop(); fade.stop(); shift.stop()
                presence.shown = presence.active; presence.level = presence.active ? 1 : 0; presence.lift = 0
                if (!presence.active) presence.content = null
            }
        }
    }
    component MotionBlock: Item {
        id: block
        default property alias contents: plane.data
        property alias source: presence.source
        readonly property var presented: presence.content
        readonly property bool active: presence.active
        property real bottomPadding: 0
        readonly property real naturalHeight: Math.ceil(plane.childrenRect.y+plane.childrenRect.height+bottomPadding)
        implicitHeight: active ? naturalHeight : 0
        height: implicitHeight
        visible: presence.shown
        opacity: presence.level
        transform: [
            MirrorStatusRow { item: block },
            LayoutShift { item: block; frozen: !block.active; lift: presence.lift; mirrorVertical: root.statusMirrored }
        ]
        FactPresence {
            id: presence
            // Wait until the row fits in the visible card before showing it.
            revealReady: (!root.statusMirrored || block.topInCard >= -.5)
                && statusCard.height+.5 >= block.topInCard+block.naturalHeight
        }
        readonly property real topInCard: {
            const geometryDependency = statusCard.height+statusContent.height+statusBody.height+factsCol.height+y+naturalHeight
                + (root.statusMirrored ? 1 : 0)
            return mapToItem(statusCard,0,0).y
        }
        Item { id: plane; width: block.width; height: childrenRect.height }
    }

    // Repeater delegates can be recreated by an unrelated snapshot. Remember
    // each displayed fact's revision so only the changed fact animates.
    property var factRevisions: ({})
    component FactMotion: QtObject {
        id: cue
        objectName: "policeFactMotion"
        required property string factKey
        property string revision: ""
        property bool available: true
        property bool ready: false
        property real level: 1
        property real lift: 0
        property real highlight: 0
        readonly property bool motionAllowed: !root.reducedMotion
        property ParallelAnimation reveal: ParallelAnimation {
            NumberAnimation { target: cue; property: "level"; to: 1; duration: root.dur(120); easing.type: Easing.OutCubic }
            NumberAnimation { target: cue; property: "lift"; to: 0; duration: root.dur(120); easing.type: Easing.OutCubic }
            NumberAnimation { target: cue; property: "highlight"; to: 0; duration: root.dur(700); easing.type: Easing.OutCubic }
        }
        function refresh() {
            if (!ready || !available || !revision) return
            const changed = root.factRevisions[factKey] !== revision
            root.factRevisions[factKey] = revision
            if (changed && motionAllowed) {
                reveal.stop(); level = Math.min(level,0.45); lift = 2
                highlight = Math.max(highlight,0.13); reveal.start()
            }
        }
        onRevisionChanged: refresh()
        onAvailableChanged: refresh()
        onMotionAllowedChanged: {
            if (!motionAllowed) { reveal.stop(); level = 1; lift = 0; highlight = 0 }
        }
        Component.onCompleted: { ready = true; refresh() }
    }
    component ToneTransition: QtObject {
        id: tone
        required property color targetColor
        property color value: "transparent"
        property bool ready: false
        readonly property bool motionAllowed: !root.reducedMotion
        property int durationMs: 250
        property ColorAnimation shift: ColorAnimation {
            target: tone; property: "value"
            duration: root.dur(tone.durationMs)
        }
        function refresh() {
            if (!ready) return
            shift.stop()
            if (!motionAllowed) value = targetColor
            else { shift.to = targetColor; shift.restart() }
        }
        onTargetColorChanged: refresh()
        onMotionAllowedChanged: refresh()
        Component.onCompleted: { ready = true; value = targetColor }
    }
    property var textColors: ({})
    component FactText: HudText {
        id: inkText
        required property string inkKey
        property color targetInk: root.cInkPrimary
        property bool ready: false
        property color shade: "#C4C4C4"
        property int fadeMs: root.animEnterMs
        color: shade
        function refresh() {
            if (!ready) return
            const next = targetInk.toString()
            let record = root.textColors[inkKey]
            if (!record || record.target !== next) {
                record = {shade: record ? record.shade : next, target: next, until: Date.now()+root.dur(root.animEnterMs)}
                root.textColors[inkKey] = record
            }
            fadeMs = Math.max(0, record.until-Date.now())
            inkFade.stop()
            if (root.reducedMotion || fadeMs === 0) shade = targetInk
            else { inkFade.to = targetInk; inkFade.restart() }
        }
        ColorAnimation { id: inkFade; target: inkText; property: "shade"; duration: root.dur(inkText.fadeMs) }
        onShadeChanged: { if (ready && root.textColors[inkKey]) root.textColors[inkKey].shade = shade.toString() }
        onTargetInkChanged: refresh()
        Component.onCompleted: {
            shade = root.textColors[inkKey] ? root.textColors[inkKey].shade : targetInk
            ready = true; refresh()
        }
        Connections {
            target: root
            function onReducedMotionChanged() { if (root.reducedMotion) { inkFade.stop(); inkText.shade = inkText.targetInk } }
        }
    }

    // One clipped line shared by radio captions and long place names. Length
    // never affects panel geometry. Reduced motion uses static text slices.
    component DispatchTicker: Item {
        id: ticker
        property string text: ""
        property string richText: ""
        property string textObjectName: ""
        property string resetKey: ""
        property font font
        property color color: root.cInkPrimary
        property bool running: true
        property bool layoutSettled: !root.layoutAnimating
        property real pixelsPerSecond: 42
        property int startPauseMs: 1200
        property int endPauseMs: 1800
        property real offset: 0
        property bool centerShortText: true
        property bool alignShortRight: false
        property int pageIndex: 0
        property bool ready: false
        readonly property string singleLine: text.replace(/[\r\n]+/g, " ")
        readonly property real overflow: Math.max(0, Math.ceil(metrics.advanceWidth(singleLine))-width)
        readonly property bool motionAllowed: !root.reducedMotion
        readonly property var pages: {
            // Scrolling never needs pagination. Avoid measuring every prefix
            // again on each intermediate width during a live resize.
            if (motionAllowed) return [singleLine]
            const out = [], chars = Array.from(singleLine)
            let line = ""
            for (const ch of chars) {
                if (line && metrics.advanceWidth(line+ch) > Math.max(1,width)) { out.push(line); line = "" }
                line += ch
            }
            if (line || !out.length) out.push(line)
            return out
        }
        FontMetrics { id: metrics; font: ticker.font }
        implicitHeight: Math.ceil(metrics.height)
        height: implicitHeight
        baselineOffset: tickerText.y + tickerText.baselineOffset
        clip: true
        Accessible.name: text
        function restart() {
            if (!ready) return
            scroll.stop(); offset = 0; pageIndex = 0
            if (running && visible && motionAllowed && layoutSettled && overflow > 0) scroll.start()
        }
        onTextChanged: Qt.callLater(restart)
        onResetKeyChanged: Qt.callLater(restart)
        onOverflowChanged: Qt.callLater(restart)
        onMotionAllowedChanged: restart()
        onRunningChanged: { if (running) restart(); else scroll.stop() }
        onLayoutSettledChanged: restart()
        onVisibleChanged: restart()
        Component.onCompleted: { ready = true; Qt.callLater(restart) }
        SequentialAnimation {
            id: scroll
            loops: Animation.Infinite
            PauseAnimation { duration: ticker.startPauseMs }
            NumberAnimation { target: ticker; property: "offset"; from: 0; to: ticker.overflow; duration: Math.max(1,Math.ceil(ticker.overflow/ticker.pixelsPerSecond*1000)); easing.type: Easing.Linear }
            PauseAnimation { duration: ticker.endPauseMs }
            PropertyAction { target: ticker; property: "offset"; value: 0 }
        }
        Timer {
            running: ticker.ready && ticker.running && ticker.visible && !ticker.motionAllowed && ticker.pages.length > 1
            repeat: true
            interval: Math.max(2000,ticker.pages[Math.min(ticker.pageIndex,ticker.pages.length-1)].length*200+800)
            onTriggered: ticker.pageIndex = (ticker.pageIndex+1)%ticker.pages.length
        }
        HudText {
            id: tickerText
            objectName: ticker.textObjectName
            readonly property rect inkBounds: metrics.tightBoundingRect(ticker.singleLine || "国")
            x: ticker.overflow > 0 ? -ticker.offset
                : ticker.alignShortRight ? Math.max(0,ticker.width-width)
                : ticker.centerShortText ? Math.max(0,(ticker.width-width)/2) : 0
            y: (ticker.height-inkBounds.height)/2-baselineOffset-inkBounds.y
            text: ticker.motionAllowed
                ? (ticker.richText.replace(/<br\s*\/?>/gi," ") || root.escapeHtml(ticker.singleLine))
                : root.escapeHtml(ticker.pages[Math.min(ticker.pageIndex,ticker.pages.length-1)])
            textFormat: Text.StyledText
            font: ticker.font
            color: ticker.color
            wrapMode: Text.NoWrap
        }
    }

    // Match the user-provided wanted-star palette and hollow/filled states.
    // These presentation states come from confirmed facts, never pixel sampling.
    readonly property color wantedWhite: "#FFFFFF"
    readonly property color wantedGrey: "#999999"
    readonly property color wantedRed: "#ED2939"
    readonly property color supportAlertInk: "#D7635F"
    readonly property color wantedInactive: "#3B3B3B"
    readonly property var wantedStyleObj: displayedStatus && displayedStatus.wantedStyle
        && reportedFact(displayedStatus.wantedStyle) !== null
        ? displayedStatus.wantedStyle : null
    readonly property string wantedDisplayState: displayedStatus && displayedStatus.action ? String(displayedStatus.action.state) : wantedStyleObj ? String(wantedStyleObj.state || "")
        : isVisualConfirmed ? "pursuit" : visualState === "lost" ? "visual_lost"
        : visualState === "reported" || visualState === "suspected" ? "reported" : "responding"
    readonly property bool wantedHeat: ["heat_known","heat_unknown"].indexOf(wantedDisplayState) >= 0
    readonly property bool wantedOutline: ["reported","heat_unknown"].indexOf(wantedDisplayState) >= 0
    readonly property color wantedTone: wantedDisplayState === "inactive" ? wantedInactive : wantedHeat ? wantedRed
        : ["pursuit","reported"].indexOf(wantedDisplayState) >= 0 ? wantedWhite : wantedGrey
    property real wantedPulse: 1
    property int wantedPulseStep: 0
    readonly property var wantedPulseLevels: [1.0, 0.5, 0.0, 0.5]
    readonly property bool wantedPulseActive: wantedDisplayState === "visual_lost" && !reducedMotion && hasAnyStatus
    onWantedPulseActiveChanged: {
        if (!wantedPulseActive) {
            wantedPulseStep = 0
            wantedPulse = 1
        }
    }
    Timer {
        id: wantedPulseTimer
        objectName: "wantedPulseTimer"
        interval: 250
        repeat: true
        running: root.wantedPulseActive
        onTriggered: {
            root.wantedPulseStep = (root.wantedPulseStep + 1) % root.wantedPulseLevels.length
            root.wantedPulse = root.wantedPulseLevels[root.wantedPulseStep]
        }
    }
    readonly property color wantedRailTone: wantedDisplayState === "visual_lost"
        ? Qt.rgba((153+102*wantedPulse)/255,(153+102*wantedPulse)/255,(153+102*wantedPulse)/255,1)
        : wantedTone
    function tintAlpha(color, alpha) {
        const c = Qt.darker(color, 1)
        return Qt.rgba(c.r,c.g,c.b,alpha)
    }
    readonly property color cPlateBg:       Qt.rgba(0.063,0.063,0.063,0.60)
    readonly property color cCaptionBg:     Qt.rgba(0.055,0.055,0.055,0.60)
    readonly property color cPlateStroke:   tintAlpha(wantedRailTone,0.62)
    readonly property color cFrameStroke:   cPlateStroke
    readonly property color cCaptionStroke: Qt.rgba(1,1,1,0.22)
    readonly property color cDivider:       Qt.rgba(1,1,1,0.13)
    readonly property color cInkPrimary:    wantedWhite
    readonly property color cInkSecondary:  "#C4C4C4"
    readonly property color cSourceText:    "#C4C4C4"
    readonly property color cInkMuted:      "#B5B9C0"
    readonly property color cInkStale:      "#B0B0B0"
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
    readonly property color cDangerBg:      Qt.rgba(0.16,0.045,0.045,0.82)
    readonly property color cWarnBg:        cPlateBg

    // --- Helper functions for independent fact timing & formatting ---------
    function ageSec(updatedAt) {
        if (updatedAt === undefined || updatedAt === null || isNaN(updatedAt)) return -1
        return displayTimeSec - Number(updatedAt)
    }

    function isFreshEnough(updatedAt, maxSec) {
        const a = ageSec(updatedAt)
        return a >= 0 && a <= (maxSec !== undefined ? maxSec : factExpireSec)
    }

    function formatAge(updatedAt, shortMode) {
        const a = ageSec(updatedAt)
        if (a < 0) return ""
        const s = Math.floor(a)
        if (s < 1) return "刚刚"
        if (s >= 60) return Math.floor(s / 60) + "分钟前"
        return s + "秒前"
    }

    function ageInk(updatedAt) {
        const a = ageSec(updatedAt)
        if (a < 0) return cInkMuted
        if (a <= 3) return cInkPrimary
        const grey = 255 - Math.min(1, (a-3)/27)*102
        return Qt.rgba(grey/255,grey/255,grey/255,1)
    }

    function factValueInk(updatedAt, forceMuted) {
        const a = ageSec(updatedAt)
        const fade = Math.max(0, Math.min(1, (a-3)/Math.max(1, factExpireSec-3)))
        // Keep old reports readable on the user-selected translucent plate.
        const grey = (255 - 79*fade)/255
        return Qt.rgba(grey,grey,grey,1)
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
    readonly property var visualObj: displayedStatus && displayedStatus.visual && displayedStatus.visual.state
                                      ? reportedFact(displayedStatus.visual) : null
    readonly property var searchObj: displayedStatus && displayedStatus.search && displayedStatus.search.state
                                      ? reportedFact(displayedStatus.search) : null
    readonly property string visualState: visualObj ? String(visualObj.state) : ""
    readonly property bool visualStale: visualObj !== null && !isFreshEnough(visualObj.updatedAt)
    readonly property bool isVisualConfirmed: !visualStale && (visualState === "visual" || visualState === "regained")
    readonly property bool isVisualLost: visualState === "lost"
    readonly property bool isStandDown: displayedStatus && displayedStatus.action
        ? displayedStatus.action.state === "inactive" : searchObj !== null && searchObj.state === "standdown"
    readonly property color visualAccent: wantedRailTone
    readonly property string visualIconState: wantedDisplayState === "inactive" ? ""
        : wantedHeat ? "reported" : wantedDisplayState === "reported" && !visualObj
        ? (visualState === "suspected" ? "suspected" : "reported") : visualState
    readonly property string visualStateLabel: {
        switch (visualState) {
        case "visual": return "目视追捕"
        case "regained": return "重新目视"
        case "lost": return "失去目视"
        case "reported": return "接到报案"
        case "suspected": return "疑似发现"
        default: return visualObj && visualObj.detail ? String(visualObj.detail)
                       : searchObj ? (isStandDown ? "各单位撤回" : "搜索通报") : ""
        }
    }
    readonly property string visualHeadline: visualStateLabel
    readonly property string searchLabel: {
        if (!searchObj) return ""
        switch (searchObj.state) {
        case "active": return "搜寻中"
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
    readonly property real primaryStatusUpdatedAt: displayedStatus && displayedStatus.action ? displayedStatus.action.updatedAt : wantedStyleObj && (wantedHeat || !visualObj)
        ? wantedStyleObj.updatedAt : visualObj ? visualObj.updatedAt : -1
    readonly property string headerLabel: displayedStatus && displayedStatus.action ? String(displayedStatus.action.label) : wantedHeat
        ? (wantedDisplayState === "heat_known" ? "区域警戒 · 特征已知" : "区域警戒 · 特征未知")
        : visualHeadline + (mergeSearch ? " · " + searchLabel : "") || (wantedStyleObj
            ? wantedDisplayState === "reported" ? "接到报案" : wantedDisplayState === "inactive" ? "未激活" : "正在响应" : "")

    readonly property var trackerObj: displayedStatus && displayedStatus.tracker && displayedStatus.tracker.state
                                       ? reportedFact(displayedStatus.tracker) : null
    readonly property bool trackerLost: trackerObj !== null && trackerObj.state === "lost"
    readonly property bool trackerStale: trackerObj !== null && !isFreshEnough(trackerObj.updatedAt)
    readonly property bool trackerMuted: trackerLost || trackerStale
    readonly property bool trackerHasNewLoc: trackerObj !== null && trackerObj.hasNewLocation === true
    readonly property string trackerLabel: trackerStale
        ? (trackerLost ? "信号丢失（旧通报）" : trackerObj.state === "restored" ? "信号恢复（旧通报）" : "追踪信号（旧通报）")
        : trackerObj ? String(trackerObj.label ||
        (trackerLost ? "追踪信号已丢失" : trackerObj.state === "restored" ? "追踪信号已恢复" : "追踪信号正常")) : ""
    function locationForDisplay(value) {
        if (!value) return null
        const fact = value.displayLocation !== undefined ? value.displayLocation : value.location
        if (!fact || !String(fact.place || "").trim() || !reportedFact(fact)) return null
        const role = fact.role || "reported"
        const deployment = fact.kind === "deployment" || ["unit_destination","police_destination",
            "deployment_destination","support_destination","search_area","police_search_area",
            "roadblock_site","business_lockdown_area","unit_area","police_operating_area",
            "police_road_closure","police_breach_target","unit_search_area","unit_response_area",
            "police_watch_area","police_response_site","perimeter_area","road_closure",
            "roadblock_location","police_operation","verification_area","unit_position",
            "unit_location","police_position"].indexOf(role) >= 0
        if (!deployment && fact.kind !== "known" && ["reported","observed","last_seen","last_sighting",
            "last_reported","possible_sighting","possible_vicinity","recorded_sighting","last_reported_vicinity",
            "nearby","last_seen_generic_site","possible_presence","outside","beyond","suspect_at_large_area",
            "camera_sighting","entered_area","reported_inside","caller_reported","alarm_site","relative_position",
            "possible_location","incident","incident_site","last_reported_incident_site","possible_incident_site"].indexOf(role) < 0) return null
        // Direct sight suppresses known-location history, never police deployment.
        const visual = value.visual
        if (!deployment && visual && ["visual","regained"].indexOf(visual.state) >= 0
            && visual.timeScope !== "historical" && reportedFact(visual)
            && !(value.wantedStyle && ["heat_known","heat_unknown","inactive"].indexOf(value.wantedStyle.state)>=0)) {
            const point = value.deploymentLocation
            return point && reportedFact(point) && String(point.place || "").trim()
                ? Object.assign({},point,{kind:"deployment"}) : null
        }
        return Object.assign({},fact,{kind: deployment ? "deployment" : "known"})
    }
    readonly property var locationObj: locationForDisplay(displayedStatus)
    readonly property var mobilityObj: displayedStatus && displayedStatus.mobility && (displayedStatus.mobility.description || displayedStatus.mobility.mode)
                                        ? reportedFact(displayedStatus.mobility) : null
    function mobilityText(fact) {
        return fact ? String(fact.description || fact.model || fact.vehicleClass
            || (isAirborne(fact) ? "空中移动" : fact.mode === "foot" ? "徒步" : "未知车辆")) : "未知车辆"
    }
    function isAirborne(fact) {
        return !!fact && (fact.mode === "airborne" || fact.reportedMode === "airborne")
    }
    readonly property string mobilityLabel: mobilityText(mobilityObj)
    readonly property var appearanceItems: {
        if (!displayedStatus) return []
        const candidates = inputPeople(displayedStatus)
        return candidates.filter(item => item && (item.description || item.marking || item.known === true
            || item.identityConfirmed === true) && reportedFact(item) !== null)
    }
    // Kept for existing single-report callers; all rendering uses the list.
    readonly property var appearanceObj: appearanceItems.length > 0 ? appearanceItems[0] : null
    readonly property var clothingRows: {
        const rows = [], labels = {top: "上装", bottom: "下装", fullBody: "全身", headgear: "头部"}
        for (const person of (displayedStatus && displayedStatus.clothing || [])) {
            const parts = person.parts || {}
            // A full outfit occupies the torso/legs region. A newer separate
            // garment supersedes it; it never creates a fourth clothing row.
            const outfit = reportedFact(parts.fullBody)
            const separates = [parts.top,parts.bottom].filter(p => reportedFact(p) !== null)
            const useOutfit = outfit && separates.every(p => Number(p.updatedAt) <= Number(outfit.updatedAt))
            for (const key of (useOutfit ? ["headgear","fullBody"] : ["headgear","top","bottom"])) {
                const part = person.parts ? person.parts[key] : null
                if (!part || !part.description || reportedFact(part) === null) continue
                rows.push({part: key, label: labels[key], subjectId: person.subjectId,
                    description: String(part.type || ""), colorKey: part.colorKey || "",
                    colorLabel: part.colorLabel || "", updatedAt: part.updatedAt})
            }
        }
        return rows
    }
    function appearanceColumnKey(person, source) {
        return person.subjectId !== "unattributed" ? person.subjectId
            : "unattributed:" + source
    }
    readonly property var appearanceColumns: {
        const columns = appearanceItems.map(p => Object.assign({}, p,
            {rows: [], columnKey: appearanceColumnKey(p,"appearance")}))
        for (const person of (displayedStatus && displayedStatus.clothing || [])) {
            const rows = clothingRows.filter(r => r.subjectId === person.subjectId)
            if (!rows.length) continue
            const found = columns.find(p => p.subjectId === person.subjectId
                && (person.subjectId !== "unattributed" || appearanceItems.filter(x => x.subjectId !== "unattributed").length < 2 || person.reportId && p.reportId === person.reportId))
            if (found) found.rows = rows
            else columns.push(Object.assign({}, person, {rows: rows, columnKey: appearanceColumnKey(person,"clothing"),
                updatedAt: Math.min(...rows.map(r => r.updatedAt))}))
        }
        const rank = {suspect_a: 0, suspect_b: 1, suspect_single: 2, jason_duval: 3, lucia_caminos: 4}
        return columns.filter(p => p.subjectId !== "suspect_c")
            .sort((a,b) => (rank[a.subjectId] ?? 5) - (rank[b.subjectId] ?? 5)).slice(0,2)
    }
    readonly property int clothingRowCount: Math.min(3,Math.max(0,...appearanceColumns.map(p => p.rows.length)))
    readonly property real personColumnWidth: (statusContent.width - (appearanceColumns.length > 1 ? 24 : 0))
        / Math.min(2, Math.max(1, appearanceColumns.length))
    FontMetrics { id: clothingMetrics; font.family: root.uiFont; font.pixelSize: root.pxBody; font.weight: Font.Medium }
    function clothingBandHeight(key) {
        return Math.ceil(clothingMetrics.height + 2)
    }
    function clothingInk(part) {
        const hue = vehiclePaint[part.colorKey] || {"khaki":"#C8B887","heather grey":"#BDC1C8"}[part.colorKey]
        if (!hue) return factValueInk(part.updatedAt, false)
        const color = Qt.darker(hue,1), level = factValueInk(part.updatedAt,false).r
        return Qt.rgba(color.r*level,color.g*level,color.b*level,1)
    }
    function appearanceSubjectLabel(item) {
        if (item.identityConfirmed === true && String(item.name || "").trim())
            return ({"杰森·杜瓦尔":"杰森","露西娅·卡米诺斯":"露西娅"})[String(item.name)] || String(item.name)
        switch (item.subjectId) {
        case "suspect_a": return "嫌犯 A"
        case "suspect_b": return "嫌犯 B"
        case "suspect_single": return "嫌犯"
        default: return "嫌疑人"
        }
    }
    function dyeTitleInk(item) {
        const age = ageSec(item.markingUpdatedAt ?? item.updatedAt)
        const level = 0.88 + 0.12*Math.exp(-Math.max(0,age)/45)
        return Qt.rgba(level,79/255*level,216/255*level,1)
    }
    function appearanceText(item) {
        const parts = [String(item.description || item.marking || "")]
            .filter((text,index,array) => text && array.indexOf(text) === index)
        return parts.join(" · ") || (item.known === true || item.identityConfirmed === true ? "已知外貌" : "")
    }
    readonly property var threatObj: displayedStatus && displayedStatus.threat && displayedStatus.threat.label
                                      ? reportedFact(displayedStatus.threat) : null
    readonly property var suspectsObj: displayedStatus && displayedStatus.suspects
        && ["identified", "multiple", "split"].indexOf(displayedStatus.suspects.state) >= 0
        ? reportedFact(displayedStatus.suspects) : null
    readonly property string locationKind: !locationObj ? "reported"
        : ["destination", "departure_location", "passed", "incident"].indexOf(locationObj.role) >= 0 ? locationObj.role
        : locationObj.source === "tracker" ? "tracker"
        : locationObj.source === "cctv" ? "cctv" : isVisualLost ? "last" : "reported"
    readonly property string locationLabel: locationObj && locationObj.kind === "deployment" ? "警力部署点" : "已知位置"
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
    function mobilityColor(fact) {
        if (!fact) return cInkSecondary
        const hue = vehiclePaint[fact.colorKey || ""]
        if (!hue) return factValueInk(fact.updatedAt, false)
        const color = Qt.darker(hue,1), level = factValueInk(fact.updatedAt,false).r
        return Qt.rgba(color.r*level,color.g*level,color.b*level,1)
    }
    readonly property color mobilityInk: mobilityColor(mobilityObj)
    // Keep native stages in the snapshot, but use one vocabulary for the
    // displayed label, glyph, emphasis and ordering.
    function supportPhase(stage, unit, direction) {
        if (direction === "outbound" && ["withdrawn","unavailable"].indexOf(stage)<0)
            return "outbound_order"
        if (unit === "路障" && (stage === "deploying" || stage === "on_scene")) return "on_scene"
        switch (stage) {
        case "requested": case "ordered": case "authorized":
        case "dispatched": case "expected": return unit === "路障" ? "pending" : "incoming"
        case "deploying": return unit === "路障" ? "on_scene" : "incoming"
        case "en_route": case "arriving": return "incoming"
        case "withdrawing": case "returning": return "leaving"
        case "refueling": case "unavailable": return "unavailable"
        default: return stage
        }
    }
    function stageGlyph(stage, unit, direction) {
        switch (supportPhase(stage,unit,direction)) {
        case "pending": return "◷"
        case "incoming": return "→"
        case "on_scene": return "▲"
        case "leaving": case "outbound_order": return "↶"
        case "withdrawn": return "⊘"
        case "unavailable": return "⊘"
        case "deploying": return "»"
        default: return "·"
        }
    }
    function stageLabel(item) {
        const unit = item.unit || "支援"
        if (item.additional === true && item.noticeOnly === true) return "请求追加" + unit
        const phase = supportPhase(item.stage,unit,item.direction)
        // Roadblocks are set rather than arriving as a responding unit.
        if (unit === "路障") {
            if (phase === "pending") return "路障待部署"
            if (phase === "on_scene") return "路障已设置"
        }
        switch (phase) {
        case "outbound_order": return unit + (unit === "空中单位" ? "返航中" : "撤离中")
        case "pending": return "等待" + unit
        case "incoming": return unit + "在途"
        case "on_scene": return unit + "已到场"
        case "leaving": return unit + (unit === "空中单位" ? "返航中" : "撤离中")
        case "withdrawn": return unit + "已撤离"
        case "unavailable": return unit + "不可用"
        case "deploying": return unit + "部署中"
        case "reported": return ""
        default: return String(item.label || unit)
        }
    }
    function visibleSupportUnit(item) {
        return item && ["空中单位","特警","战术单位","国安局","军方","坦克","路障","警犬","水上单位","海岸警卫队"].indexOf(item.unit) >= 0
    }
    readonly property var availableDeploymentItems: {
        if (!status || !status.deployments) return []
        const ranks = {on_scene:0, incoming:1, deploying:1, pending:2,
                       reported:3, unavailable:4, outbound_order:5, leaving:5, withdrawn:6}
        return status.deployments.filter(function(item) {
            if (!visibleSupportUnit(item) || !item.stage || item.stage === "reported" || !inputFact(item)) return false
            const until = Math.max(Number(item.updatedAt) + root.deploymentDurationSec,
                                  Number(root.deploymentHoldUntil[item.unit + ":" + item.updatedAt] || 0))
            if (root.currentTimeSec > until) return false
            return true
        }).slice().sort(function(a, b) {
            return (ranks[root.supportPhase(a.stage,a.unit,a.direction)] ?? 99)
                 - (ranks[root.supportPhase(b.stage,b.unit,b.direction)] ?? 99)
        })
    }
    readonly property var availableSupportItems: availableDeploymentItems.concat(
        (status && status.deploymentPlans || []).filter(item => visibleSupportUnit(item) && inputFact(item)
            && ageSec(item.updatedAt) <= root.deploymentDurationSec && item.stage !== "reported")
            .map(item => Object.assign({},item,{noticeOnly:true}))).concat(
            status && visibleSupportUnit(status.deploymentNotice) && status.deploymentNotice.stage !== "reported" && inputFact(status.deploymentNotice)
            && ageSec(status.deploymentNotice.updatedAt) <= deploymentDurationSec
            ? [Object.assign({},status.deploymentNotice,{noticeOnly:true})] : [])
    property var settledDeployments: []
    property var retainedDeploymentItems: []
    property var supportQueue: []
    property var supportNotice: null
    property var supportSeen: ({})
    property bool supportTransitionActive: false
    property real supportTransitionProgress: 0
    readonly property var deploymentItems: {
        const items = statusPresence.exiting ? retainedDeploymentItems
            : settledDeployments.filter(item => availableDeploymentItems.some(current => current.unit === item.unit))
        const order = {"空中单位":0,"战术单位":1,"特警":1,"国安局":1,"路障":3}
        return items.slice().sort((a,b) => (order[a.unit] ?? 2)-(order[b.unit] ?? 2))
    }
    function supportKey(item) { return item.unit + (item.noticeOnly ? ":plan" : "") }
    function supportSignature(item) { return supportKey(item)+":"+supportPhase(item.stage,item.unit,item.direction) }
    function settleSupport(item) {
        if (item.noticeOnly) return
        const old = settledDeployments.find(value => value.unit === item.unit)
        if (JSON.stringify(old) === JSON.stringify(item)) return
        settledDeployments = settledDeployments.filter(old => old.unit !== item.unit).concat([item])
    }
    function synchronizeSupport() {
        if (!presentationReady) return
        if (!showStatus || !status || !Object.keys(status).length) {
            supportHold.stop(); supportTransition.stop(); supportTransitionActive = false
            supportNotice = null; supportQueue = []; supportSeen = ({}); settledDeployments = []
            refreshStatusPresentation(); return
        }
        const items = availableSupportItems, seen = Object.assign({},supportSeen)
        settledDeployments = settledDeployments.filter(old => availableDeploymentItems.some(item => item.unit === old.unit))
        supportQueue = supportQueue.filter(old => items.some(item => supportKey(item) === supportKey(old)))
        for (const item of items) {
            const signature = supportSignature(item), key = supportKey(item)
            if (seen[key] === signature) {
                if (supportNotice && supportSignature(supportNotice) === signature) supportNotice = item
                else if (supportQueue.some(old => supportKey(old) === key))
                    supportQueue = supportQueue.map(old => supportKey(old) === key ? item : old)
                else settleSupport(item)
                continue
            }
            seen[key] = signature
            if (ageSec(item.updatedAt) >= 2) {
                // Resuming an older snapshot must not replay a fresh notice.
                supportQueue = supportQueue.filter(old => supportKey(old) !== key)
                if (supportNotice && supportKey(supportNotice) === key) {
                    supportHold.stop(); supportTransition.stop(); supportTransitionActive = false
                    supportNotice = null; majorPresence.dismiss()
                }
                settleSupport(item)
            }
            else if (supportNotice && supportKey(supportNotice) === key && !supportTransitionActive) {
                supportNotice = item; supportHold.restart()
            } else supportQueue = supportQueue.filter(old => supportKey(old) !== key).concat([item])
        }
        for (const key of Object.keys(seen)) if (!items.some(item => supportKey(item) === key)) delete seen[key]
        supportSeen = seen
        if (supportNotice && !items.some(item => supportKey(item) === supportKey(supportNotice))) {
            supportHold.stop(); supportTransition.stop(); supportTransitionActive = false; supportNotice = null
        }
        beginSupportNotice()
        refreshStatusPresentation()
    }
    function beginSupportNotice() {
        if (supportNotice || !supportQueue.length) return
        supportNotice = supportQueue[0]; supportQueue = supportQueue.slice(1)
        refreshStatusPresentation(); supportHold.restart()
    }
    function transferSupport() {
        if (!supportNotice) return
        supportTransitionProgress = 0
        supportTransitionActive = !reducedMotion
        settleSupport(supportNotice)
        if (supportTransitionActive) supportTransition.restart()
        else finishSupportTransfer()
    }
    function finishSupportTransfer() {
        majorPresence.dismiss()
        supportTransitionActive = false; supportNotice = null
        refreshStatusPresentation(); beginSupportNotice()
    }
    Timer { id: supportHold; interval: 2000; onTriggered: root.transferSupport() }
    NumberAnimation {
        id: supportTransition; target: root; property: "supportTransitionProgress"; from: 0; to: 1
        duration: root.sideExitMs; easing.type: Easing.Linear; onFinished: root.finishSupportTransfer()
    }
    onAvailableDeploymentItemsChanged: Qt.callLater(synchronizeSupport)
    onAvailableSupportItemsChanged: Qt.callLater(synchronizeSupport)
    onShowStatusChanged: Qt.callLater(synchronizeSupport)

    ListModel { id: peopleModel; dynamicRoles: true }
    function personIndex(key) {
        for (let i=0; i<peopleModel.count; ++i)
            if (peopleModel.get(i).fact.columnKey === key) return i
        return -1
    }
    function syncPeopleModel() {
        const wanted = appearanceColumns.map(p => p.columnKey)
        for (let i=peopleModel.count-1; i>=0; --i) {
            const row=peopleModel.get(i)
            if (wanted.indexOf(row.fact.columnKey) < 0) {
                if (reducedMotion) peopleModel.remove(i)
                else peopleModel.setProperty(i,"retiring",true)
            }
        }
        appearanceColumns.forEach(function(person, slot) {
            const i=personIndex(person.columnKey), signature=JSON.stringify(person)
            if (i < 0) {
                // A replacement must not briefly expose a third column while
                // an old unattributed report is still fading out.
                if (peopleModel.count >= 2)
                    for (let j=peopleModel.count-1;j>=0;--j)
                        if (peopleModel.get(j).retiring) { peopleModel.remove(j); break }
                peopleModel.append({fact:person,signature:signature,retiring:false,activeSlot:slot})
            }
            else {
                if (peopleModel.get(i).signature !== signature) {
                    peopleModel.setProperty(i,"fact",person)
                    peopleModel.setProperty(i,"signature",signature)
                }
                peopleModel.setProperty(i,"activeSlot",slot)
                peopleModel.setProperty(i,"retiring",false)
                if (i !== slot) peopleModel.move(i,slot,1)
            }
        })
    }
    function finishPersonExit(key) {
        const i=personIndex(key)
        if (i>=0 && peopleModel.get(i).retiring) peopleModel.remove(i)
    }
    onAppearanceColumnsChanged: syncPeopleModel()

    // Keep delegates keyed by unit. A new phase updates the same chip; removed
    // units remain only for their 90ms fade, without changing reported facts.
    ListModel { id: deploymentModel; dynamicRoles: true }
    function deploymentIndex(unit) {
        for (let i = 0; i < deploymentModel.count; i++)
            if (deploymentModel.get(i).fact.unit === unit) return i
        return -1
    }
    function syncDeploymentModel() {
        if (!deploymentModel) return
        const wanted = deploymentItems.map(item => item.unit)
        for (let i = deploymentModel.count-1; i >= 0; i--) {
            const row = deploymentModel.get(i)
            if (wanted.indexOf(row.fact.unit) < 0) {
                if (reducedMotion) deploymentModel.remove(i)
                else if (!row.retiring) {
                    holdGeometry()
                    deploymentModel.setProperty(i, "retiring", true)
                }
            }
        }
        deploymentItems.forEach(function(item, position) {
            let index = deploymentIndex(item.unit)
            const signature = JSON.stringify(item)
            if (index < 0) {
                deploymentModel.insert(position, {fact: item, signature: signature, retiring: false, activeSlot: position})
            } else {
                if (deploymentModel.get(index).signature !== signature) {
                    deploymentModel.setProperty(index, "fact", item)
                    deploymentModel.setProperty(index, "signature", signature)
                }
                deploymentModel.setProperty(index, "retiring", false)
                deploymentModel.setProperty(index,"activeSlot",position)
                if (index !== position) deploymentModel.move(index,position,1)
            }
        })
    }
    function finishDeploymentExit(unit) {
        const index = deploymentIndex(unit)
        if (index >= 0 && deploymentModel.get(index).retiring) deploymentModel.remove(index)
    }
    onDeploymentItemsChanged: syncDeploymentModel()
    onReducedMotionChanged: {
        syncDeploymentModel()
        syncPeopleModel()
        if (reducedMotion) {
            wantedPulse = 1
            if (supportTransitionActive) { supportTransition.stop(); finishSupportTransfer() }
        }
    }
    Component.onCompleted: { presentationReady = true; refreshStatusPresentation(); synchronizeSupport(); syncDeploymentModel(); syncPeopleModel() }
    readonly property real deploymentChipNaturalWidth: Math.ceil(Math.max(0,
        ...deploymentItems.map(item => supportMetrics.advanceWidth(stageLabel(item))))+33)
    readonly property bool showDeploymentChip: deploymentItems.length > 0
    readonly property bool supportArrived: deploymentItems.some(item => item.stage === "on_scene")
    // A general identity report may refer to someone else. Keep its own age in
    // a quiet header badge only where the confirmed target has no spoken name.
    readonly property bool identityInAppearanceHeader: appearanceItems.some(person => person.identityConfirmed === true && !String(person.name || "").trim())
    readonly property bool showSuspectsChip: false
    readonly property bool threatConfirmed: threatObj !== null && threatObj.certainty === "confirmed"
    function inputMajorEvent() {
        return null // This presentation slot now belongs exclusively to support.
    }
    readonly property var majorEventObj: inputMajorEvent()
    onMajorEventObjChanged: { if (!majorEventObj) holdGeometry(); refreshStatusPresentation() }
    readonly property bool hasAnyStatus: inputStatusVisible(status)

    // --- Derived caption fields (never mutate status!) ---------------------
    property string timedCaptionKey: ""
    property real timedCaptionAt: -1
    function syncCaptionClock() {
        const key = caption ? String(caption.identity || caption.audioId || caption.text || "") : ""
        if (key !== timedCaptionKey) { timedCaptionKey = key; timedCaptionAt = -1 }
        if (!caption) return
        if (caption.updatedAt !== undefined && isFinite(Number(caption.updatedAt)))
            timedCaptionAt = Number(caption.updatedAt)
        else {
            const report = status && status.lastReport
            if (report && caption.audioId && report.asset_id === caption.audioId && isFinite(Number(report.updatedAt)))
                timedCaptionAt = Number(report.updatedAt)
        }
    }
    // Only complete, unambiguous visual-only messages may be collapsed into
    // the status headline. Tactical speech is always retained verbatim.
    function visualOnlyMessage(text) {
        const key = String(text).toLowerCase().replace(/[\s，。！？、；：,.!?;:’']/g, "")
        if (["失去目视","失去目视继续搜索","lostvisual","lostvisualcontinuingthesearch"].indexOf(key) >= 0) return "lost"
        if (["报告目视","恢复目视","已恢复目视","visualconfirmed","visualregained"].indexOf(key) >= 0) return "visual"
        return ""
    }
    readonly property string captionVisualOnly: visualOnlyMessage(captionDisplayPlain)
    readonly property bool captionRedundant: hasAnyStatus && !captionProvisional && visualObj !== null
        && !visualStale && captionVisualOnly !== ""
        && (captionVisualOnly === "lost" ? visualState === "lost"
            && (!/搜索|search/i.test(captionDisplayPlain) || mergeSearch) : isVisualConfirmed)
    readonly property bool captionSuperseded: hasAnyStatus && !captionProvisional && visualObj !== null
        && captionVisualOnly !== "" && timedCaptionAt >= 0
        && timedCaptionAt < Number(visualObj.updatedAt)
        && (captionVisualOnly === "lost" ? isVisualConfirmed : visualState === "lost")
    function captionPlain(value) {
        if (!value) return ""
        const stable = String(value.stableText || ""), draft = String(value.provisionalText || "")
        return stable.length || draft.length ? stable+draft : String(value.text || "")
    }
    function captionKey(value) {
        return value ? JSON.stringify([String(value.identity || value.audioId || captionPlain(value)),
            String(value.audioId || "")]) : ""
    }
    function captionRole(value) {
        const role = value ? String(value.speakerRole || "").trim().toLowerCase() : ""
        if (["dispatcher","dispatch","central_dispatch","中央调度"].indexOf(role) >= 0) return "dispatcher"
        if (["officer","警员"].indexOf(role) >= 0) return "officer"
        return ["air_dispatch", "military", "air_unit"].indexOf(role) >= 0 ? role : ""
    }
    function captionLabel(role) {
        return role === "dispatcher" ? "调度中心" : role === "officer" ? "警员"
            : role === "air_dispatch" ? "空中支援" : role === "military" ? "军方"
            : role === "air_unit" ? "空中单位" : "警频"
    }
    function captionTime(value) {
        if (!value) return -1
        if (value.updatedAt !== undefined && isFinite(Number(value.updatedAt))) return Number(value.updatedAt)
        const report = status && status.lastReport
        if (report && value.audioId && report.asset_id === value.audioId && isFinite(Number(report.updatedAt))) return Number(report.updatedAt)
        return -1
    }
    function captionIsVisible(value) {
        if (!showCaption || !hasVideoArea || !value || value.visible === false || !captionPlain(value).trim()) return false
        if (captionRole(value) === "military") return true
        const plain = captionPlain(value), visual = visualOnlyMessage(plain)
        if (hasAnyStatus && value.provisional !== true && visualObj !== null && visual !== "") {
            if (!visualStale && (visual === "lost" ? visualState === "lost"
                && (!/搜索|search/i.test(plain) || mergeSearch) : isVisualConfirmed)) return false
            const at = captionTime(value)
            if (at >= 0 && at < Number(visualObj.updatedAt)
                && (visual === "lost" ? isVisualConfirmed : visualState === "lost")) return false
        }
        return true
    }
    readonly property bool captionVisible: visibleCaptionInputs.length > 0
    readonly property bool captionProvisional: caption ? caption.provisional === true : false
    readonly property string captionStable: caption && caption.stableText ? String(caption.stableText) : ""
    readonly property string captionDraft:  caption && caption.provisionalText ? String(caption.provisionalText) : ""
    readonly property string captionFallback: caption && caption.text ? String(caption.text) : ""
    readonly property string captionDisplayPlain: (captionStable.length > 0 || captionDraft.length > 0)
                                                  ? (captionStable + captionDraft) : captionFallback
    readonly property string captionSourceText: (caption && caption.sourceText) ? String(caption.sourceText) : ""
    readonly property string captionSpeakerRole: captionRole(caption)
    readonly property string captionSpeakerLabel: captionLabel(captionSpeakerRole)
    readonly property bool captionShowEnglish: (showSourceText || caption && caption.showEnglish === true) && captionSourceText.length > 0
    readonly property string captionIdentity: caption ? String(caption.identity || "") + "|" + captionDisplayPlain : ""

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
    readonly property real statusRestingOpacity: captionVisible || supportNotice !== null

                                                 ? 1.0 : 0.88

    // When GameSub is configured at "top" AND actively displaying, relocate the
    // police caption strip just above GTA's native subtitle band (76% H) so it
    // never collides with top-centered GameSub text.
    readonly property bool relocateCaptionAboveNative: !radioPlacement && radioPosition === "topLeft"
        && gameSubActive && gameSubPosition === "top"
    readonly property bool captionOutsideStack: radioPlacement !== null || statusPlacement !== null
        || radioPosition !== statusPosition || relocateCaptionAboveNative
    readonly property rect statusBounds: statusPresence.shown
        ? Qt.rect(videoRect.x + (policeStack.x+(statusWrapper.x+statusCard.x)*policeStack.scale)*hudScale,
                  videoRect.y + (policeStack.y+(statusWrapper.y+statusCard.y)*policeStack.scale)*hudScale,
                  statusCard.width*hudScale*policeStack.scale, statusCard.height*hudScale*policeStack.scale)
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
            readonly property real marginX: root.hudLeftMargin
            readonly property real marginY: root.hudTopMargin + (root.hudScale > 0 ? root.topInset/root.hudScale : 0)
            readonly property real captionMaxWidth: root.captionWidthLimit
            function bottomEdge(margin) {
                return Math.min(height-margin, root.hudScale > 0
                    ? (root.height-root.videoRect.y-root.bottomInset)/root.hudScale-marginX : height-margin)
            }
            readonly property real statusBottomEdge: bottomEdge(root.radioAlignRight && root.radioAnchoredBelow
                ? root.hudBottomMargin : root.detachedCardBottomMargin)

            // -------------------------------------------------------------------
            // Corner stack: top-left grows down; bottom-right grows up.
            // -------------------------------------------------------------------
            Item {
                id: policeStack
                objectName: "policeStatusPlacement"
                x: root.statusPlacement ? root.statusPlacement.x*videoStage.width
                    : root.bottomRight ? videoStage.width-videoStage.marginX-width : videoStage.marginX
                y: root.statusPlacement ? root.statusPlacement.y*videoStage.height
                    : root.bottomRight ? videoStage.statusBottomEdge-height : videoStage.marginY
                scale: root.statusPlacement ? root.statusPlacement.scale : 1
                transformOrigin: Item.TopLeft
                width: Math.max(statusWrapper.width,majorEventWrapper.width,topCaptionHost.width)
                height: statusSlot.height+majorEventWrapper.height+topCaptionHost.height

                // ===============================================================
                // 1. STATUS INDICATOR CAPSULE (Confirmed Facts Only)
                // ===============================================================
                Item {
                    id: statusSlot
                    x: root.bottomRight ? policeStack.width-width : 0
                    y: root.bottomRight ? topCaptionHost.height+majorEventWrapper.height : 0
                    width: statusWrapper.width
                    height: statusSlotH.value
                    DampedScalar {
                        id: statusSlotH
                        target: statusPresence.shown ? statusWrapper.height : 0
                        deferred: false
                        settleHidden: statusPresence.shown && statusPresence.progress > 0
                            || ((!captionBoxTop.shown || root.captionOutsideStack || captionBoxTop.entering)
                                && (!majorPresence.shown || majorPresence.entering))
                    }
                }
                Item {
                    id: statusWrapper
                    objectName: "policeStatusCard"
                    x: statusSlot.x
                    y: statusSlot.y + (root.bottomRight ? statusSlot.height-height : 0)
                    width: Math.min(root.nativeMinimapWidth,cardW.value)
                    height: cardH.value
                    visible: statusPresence.shown
                    property bool entryLayoutReady: true
                    opacity: entryLayoutReady ? 1 : 0
                    // The native window can have been hidden. Let its first
                    // layout polish finish before measuring the seed's centre.
                    Timer {
                        id: statusEntryMeasure
                        interval: root.reducedMotion ? 0 : 32
                        onTriggered: {
                            root.arrangeStatusContent()
                            cardW.snap(); cardH.snap()
                            statusWrapper.entryLayoutReady = true
                        }
                    }
                    SidePresence {
                        id: statusPresence
                        revealReady: statusWrapper.entryLayoutReady && statusSlot.height+0.5 >= statusWrapper.height
                        onPreparingEntry: {
                            statusWrapper.entryLayoutReady = false
                            cardW.snap(); cardH.snap()
                            statusEntryMeasure.restart()
                        }
                        onRetired: {
                            if (!root.status) {
                                root.displayedStatusSignature = ""
                                root.displayedStatus = null
                                root.factRevisions = ({}); root.textColors = ({})
                            } else if (root.showStatus && !root.inputStatusVisible(root.status)) {
                                root.displayedStatusSignature = ""
                                root.displayedStatus = null
                            }
                        }
                    }

                    Rectangle {
                        id: statusCard
                        objectName: "policeStatusPanel"
                        // Veyra native D3D12 video-cutout integration (passive = never eats clicks)
                        readonly property bool videoCover: statusWrapper.visible && statusWrapper.opacity > 0.01
                        readonly property bool passiveVideoCover: true
                        readonly property real coverRadius: radius

                        readonly property int leftPadding: root.statusHorizontalPadding
                        readonly property int rightPadding: root.statusHorizontalPadding
                        readonly property real targetWidth: root.desiredStatusWidth
                        readonly property real targetHeight: root.hasAnyStatus || statusPresence.shown
                            ? Math.min(root.statusHeightLimit, Math.ceil(statusContent.implicitHeight+18)) : 0
                        readonly property real shownWidth: cardW.value
                        readonly property bool widthAnimating: cardW.animating
                        x: root.statusAlignRight ? statusWrapper.width-width : 0
                        y: (statusWrapper.height-height)/2
                        width: root.revealWidth(statusWrapper.width,statusPresence.progress)
                        height: root.revealHeight(statusWrapper.height,statusPresence.progress)
                        DampedScalar { id: cardW; objectName: "policeCardWidthMotion"; target: statusCard.targetWidth; deferred: root.geometryHolding && target < value; settleHidden: !statusPresence.shown || statusPresence.progress === 0 }
                        DampedScalar { id: cardH; objectName: "policeCardHeightMotion"; target: statusCard.targetHeight; deferred: root.geometryHolding && target < value; settleHidden: !statusPresence.shown || statusPresence.progress === 0 }
                        radius: root.statusCornerRadius
                        color: root.cPlateBg
                        border.width: 0
                        clip: true

                        Column {
                            id: statusContent
                            objectName: "policeStatusContent"
                            opacity: root.statusRestingOpacity
                            x: statusCard.leftPadding-statusCard.x
                            y: root.statusMirrored ? statusCard.height-height-9 : 9
                            readonly property real targetInnerWidth: Math.max(0,statusCard.targetWidth-statusCard.leftPadding-statusCard.rightPadding)
                            width: targetInnerWidth
                            spacing: 0
                            Behavior on opacity { NumberAnimation { duration: root.dur(root.animEnterMs) } }

                            Column {
                                id: statusBody
                                objectName: "policeStatusBody"
                                transform: MirrorStatusRow { item: statusBody }
                                width: parent.width
                                spacing: 7

                                // --- ROW A: Primary Visual Status (First-Glance #1) ---
                                RowLayout {
                                    id: headerRow
                                    layoutDirection: root.statusMirrored ? Qt.RightToLeft : Qt.LeftToRight
                                    readonly property real edgeWidth: Math.max(18,visualAge.visible ? visualAge.contentWidth : 0)
                                    width: parent.width
                                    spacing: 7
                                    visible: root.visualObj !== null || root.searchObj !== null || root.wantedStyleObj !== null
                                    opacity: visualMotion.level
                                    transform: [
                                        MirrorStatusRow { item: headerRow },
                                        Translate { y: (root.statusMirrored ? -1 : 1)*visualMotion.lift }
                                    ]
                                    FactMotion {
                                        id: visualMotion
                                        factKey: "visual"
                                        available: headerRow.visible
                                        revision: JSON.stringify([root.headerLabel, root.primaryStatusUpdatedAt,
                                            root.mergeSearch && root.searchObj && root.searchObj.updatedAt])
                                    }

                                    Item {
                                        Layout.preferredWidth: headerRow.edgeWidth
                                        Layout.minimumWidth: headerRow.edgeWidth
                                        Layout.maximumWidth: headerRow.edgeWidth
                                        Layout.preferredHeight: 18
                                        // Crisp vector glyph drawn in Canvas (color-independent shape!)
                                        HudCanvas {
                                            id: visualIcon
                                            width: 18; height: 18
                                            anchors.left: parent.left
                                            anchors.verticalCenter: parent.verticalCenter
                                            property string stateKey: root.visualIconState
                                            property color accentColor: root.visualAccent
                                            onStateKeyChanged: requestPaint()
                                            onAccentColorChanged: requestPaint()
                                            onPaint: ctx => {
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

                                    }

                                    HudText {
                                        objectName: "policeVisualHeadline"
                                        Layout.alignment: Qt.AlignVCenter
                                        Layout.fillWidth: true
                                        text: root.headerLabel
                                        horizontalAlignment: Text.AlignHCenter
                                        color: root.isStandDown ? root.cInkSecondary : root.cInkPrimary
                                        font.pixelSize: root.mergeSearch ? root.pxBody : root.pxHeadline
                                        elide: Text.ElideRight
                                    }

                                    // Independent visual-state age tag
                                    HudText {
                                        id: visualAge
                                        objectName: "policeVisualAge"
                                        transform: LayoutShift { item: visualAge }
                                        Layout.alignment: Qt.AlignVCenter
                                        visible: root.primaryStatusUpdatedAt >= 0
                                        text: root.formatAge(root.primaryStatusUpdatedAt, false)
                                        color: root.ageInk(root.primaryStatusUpdatedAt)
                                        font.pixelSize: root.pxMeta
                                        Layout.preferredWidth: headerRow.edgeWidth
                                        Layout.minimumWidth: headerRow.edgeWidth
                                        Layout.maximumWidth: headerRow.edgeWidth
                                        horizontalAlignment: root.statusMirrored ? Text.AlignLeft : Text.AlignRight
                                    }
                                }

                                RowLayout {
                                    id: searchDetail
                                    objectName: "policeSearchDetail"
                                    layoutDirection: root.statusMirrored ? Qt.RightToLeft : Qt.LeftToRight
                                    width: parent.width
                                    visible: false
                                    spacing: 7
                                    opacity: searchMotion.level
                                    transform: [
                                        MirrorStatusRow { item: searchDetail },
                                        Translate { y: (root.statusMirrored ? -1 : 1)*searchMotion.lift }
                                    ]
                                    FactMotion {
                                        id: searchMotion
                                        factKey: "search"
                                        available: root.searchObj !== null
                                        revision: JSON.stringify([root.searchLabel, root.searchObj && root.searchObj.updatedAt])
                                    }
                                    HudText {
                                        Layout.fillWidth: true
                                        text: root.mergeSearch ? "搜索通报" : root.searchLabel
                                            horizontalAlignment: Text.AlignHCenter
                                        color: root.searchObj ? root.factValueInk(root.searchObj.updatedAt, false) : root.cInkSecondary
                                        font.pixelSize: root.pxMeta
                                    }
                                    HudText {
                                        objectName: "policeSearchAge"
                                        visible: false
                                        text: root.searchObj ? root.formatAge(root.searchObj.updatedAt, false) : ""
                                        color: root.searchObj ? root.ageInk(root.searchObj.updatedAt) : root.cInkMuted
                                        font.pixelSize: root.pxMeta
                                        Layout.preferredWidth: root.ageColumnWidth
                                        Layout.minimumWidth: root.ageColumnWidth
                                        Layout.maximumWidth: root.ageColumnWidth
                                        horizontalAlignment: Text.AlignRight
                                    }
                                }

                                // Subtle divider between status/sensor layer and last-known facts
                                Rectangle {
                                    id: statusDivider
                                    objectName: "policeStatusDivider"
                                    transform: MirrorStatusRow { item: statusDivider }
                                    width: parent.width
                                    height: 1
                                    color: root.cDivider
                                    visible: root.visualObj !== null && !root.isStandDown
                                        && (root.mobilityObj !== null || root.locationObj !== null
                                            || root.appearanceColumns.length > 0 || root.threatObj !== null
                                            || root.showSuspectsChip || root.showDeploymentChip)
                                }

                                // --- ROW C: Last Confirmed Intel (Vehicle/Mode + Location/Source) ---
                                // Each fact tracks & displays its OWN independent age.
                                // All reported location roles share the "最后位置" title.
                                // and dims naturally by age so stale facts never look freshly updated.
                                Column {
                                    id: factsCol
                                    transform: [
                                        MirrorStatusRow { item: factsCol },
                                        LayoutShift { item: factsCol; mirrorVertical: root.statusMirrored }
                                    ]
                                    width: parent.width
                                    spacing: 5
                                    visible: !root.isStandDown

                                MotionBlock {
                                    id: mobilityBlock
                                    width: parent.width
                                    source: root.mobilityObj && !root.isStandDown ? root.mobilityObj : null
                                    // Structured Vehicle/Mode row
                                    RowLayout {
                                        id: mobilityRow
                                        layoutDirection: root.statusMirrored ? Qt.RightToLeft : Qt.LeftToRight
                                        width: parent.width
                                        spacing: 7
                                        opacity: mobilityMotion.level
                                        transform: Translate { y: mobilityMotion.lift }
                                        FactMotion {
                                            id: mobilityMotion
                                            factKey: "mobility"
                                            available: mobilityBlock.presented !== null
                                            revision: JSON.stringify([root.mobilityText(mobilityBlock.presented), mobilityBlock.presented && mobilityBlock.presented.colorKey,
                                                mobilityBlock.presented && mobilityBlock.presented.updatedAt])
                                        }

                                        HudText {
                                            objectName: "policeMobilityLabel"
                                            Layout.alignment: Qt.AlignVCenter
                                            text: (mobilityBlock.presented && (mobilityBlock.presented.mode === "foot"
                                                || root.isAirborne(mobilityBlock.presented))) ? "移动" : "载具"
                                            horizontalAlignment: Text.AlignHCenter
                                            color: root.cInkMuted
                                            font.pixelSize: root.pxMeta
                                            Layout.preferredWidth: root.labelColumnWidth
                                            Layout.minimumWidth: root.labelColumnWidth
                                            Layout.maximumWidth: root.labelColumnWidth
                                        }

                                        // Mode micro-glyph (car / foot / boat / aircraft)
                                        HudCanvas {
                                            objectName: "policeMobilityGlyph"
                                            Layout.preferredWidth: root.glyphColumnWidth
                                            Layout.minimumWidth: root.glyphColumnWidth
                                            Layout.maximumWidth: root.glyphColumnWidth
                                            Layout.preferredHeight: 14
                                            Layout.alignment: Qt.AlignVCenter
                                            property string modeKey: root.isAirborne(mobilityBlock.presented) ? "aircraft"
                                                : mobilityBlock.presented ? (mobilityBlock.presented.mode || "car") : "car"
                                            onModeKeyChanged: requestPaint()
                                            onPaint: ctx => {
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
                                                } else if (modeKey === "aircraft") {
                                                    ctx.beginPath()
                                                    ctx.moveTo(7, 1.3)
                                                    ctx.lineTo(8.1, 5.1); ctx.lineTo(12.3, 8.5)
                                                    ctx.lineTo(8.1, 7.5); ctx.lineTo(7.9, 10.4); ctx.lineTo(9.2, 12)
                                                    ctx.lineTo(7, 11.4); ctx.lineTo(4.8, 12)
                                                    ctx.lineTo(6.1, 10.4); ctx.lineTo(5.9, 7.5)
                                                    ctx.lineTo(1.7, 8.5); ctx.lineTo(5.9, 5.1)
                                                    ctx.closePath(); ctx.stroke()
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

                                        FactText {
                                            text: root.mobilityText(mobilityBlock.presented)
                                            horizontalAlignment: Text.AlignHCenter
                                            Accessible.name: root.mobilityText(mobilityBlock.presented) + (mobilityBlock.presented && mobilityBlock.presented.colorLabel
                                                ? "，" + mobilityBlock.presented.colorLabel : "")
                                            objectName: "policeMobilityValue"
                                            Layout.minimumWidth: 0
                                            Layout.alignment: Qt.AlignVCenter
                                            inkKey: "mobility"
                                            targetInk: root.mobilityColor(mobilityBlock.presented)
                                            Rectangle { objectName: "policeVehicleHighlight"; anchors.fill: parent; radius: 1; color: "white"; opacity: mobilityMotion.highlight; z: -1 }
                                            font.pixelSize: root.pxBody
                                            elide: Text.ElideRight
                                            wrapMode: Text.NoWrap
                                            maximumLineCount: 1
                                            Layout.fillWidth: true
                                        }

                                        // Independent mobility age
                                        HudText {
                                            objectName: "policeMobilityAge"
                                            Layout.alignment: Qt.AlignVCenter
                                            visible: false
                                            text: mobilityBlock.presented ? root.formatAge(mobilityBlock.presented.updatedAt, false) : ""
                                            color: mobilityBlock.presented ? root.ageInk(mobilityBlock.presented.updatedAt) : root.cInkMuted
                                            font.pixelSize: root.pxMeta
                                            Layout.preferredWidth: root.ageColumnWidth
                                            Layout.minimumWidth: root.ageColumnWidth
                                            Layout.maximumWidth: root.ageColumnWidth
                                            horizontalAlignment: Text.AlignRight
                                        }
                                    }

                                }
                                MotionBlock {
                                    id: locationBlock
                                    width: parent.width
                                    source: root.locationObj
                                    // Structured Location + Direction + Source row
                                    RowLayout {
                                        width: parent.width
                                        layoutDirection: root.statusMirrored ? Qt.RightToLeft : Qt.LeftToRight
                                        spacing: 7
                                        opacity: locationMotion.level
                                        transform: Translate { y: locationMotion.lift }
                                        FactMotion {
                                            id: locationMotion
                                            factKey: "location"
                                            available: locationBlock.presented !== null
                                            revision: JSON.stringify([locationBlock.presented && locationBlock.presented.place,
                                                locationBlock.presented && locationBlock.presented.updatedAt])
                                        }

                                        // One location title; the original role remains in metadata.
                                        HudText {
                                            objectName: "policeLocationLabel"
                                            Layout.alignment: Qt.AlignVCenter
                                            text: locationBlock.presented ? (locationBlock.presented.kind === "deployment" ? "警力部署点" : "已知位置") : ""
                                            horizontalAlignment: Text.AlignHCenter
                                            color: root.locationAccent
                                            font.pixelSize: root.pxMeta
                                            Layout.preferredWidth: root.labelColumnWidth
                                            Layout.minimumWidth: root.labelColumnWidth
                                            Layout.maximumWidth: root.labelColumnWidth
                                        }

                                        // Crisp location pin glyph (aligns column identically with vehicle row!)
                                        HudCanvas {
                                            objectName: "policeLocationGlyph"
                                            Layout.preferredWidth: root.glyphColumnWidth
                                            Layout.minimumWidth: root.glyphColumnWidth
                                            Layout.maximumWidth: root.glyphColumnWidth
                                            Layout.preferredHeight: 14
                                            Layout.alignment: Qt.AlignVCenter
                                            baselineOffset: 11
                                            property color pinInk: root.locationAccent
                                            onPinInkChanged: requestPaint()
                                            onPaint: ctx => {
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

                                        // Place only; long names stay within the card's value column.
                                        DispatchTicker {
                                            objectName: "policeLocationValue"
                                            Layout.minimumWidth: 0
                                            Layout.alignment: Qt.AlignVCenter
                                            Layout.fillWidth: true
                                            text: locationBlock.presented ? String(locationBlock.presented.place) : ""
                                            color: locationBlock.presented ? root.factValueInk(locationBlock.presented.updatedAt, false) : root.cInkPrimary
                                            font.family: root.uiFont
                                            font.pixelSize: root.pxBody
                                            font.weight: Font.Medium
                                            pixelsPerSecond: 28
                                            Rectangle { objectName: "policeLocationHighlight"; anchors.fill: parent; radius: 1; color: "white"; opacity: locationMotion.highlight; z: -1 }
                                        }

                                        // Independent location age (NEVER reset by air-support or tracker-without-coord!)
                                        HudText {
                                            objectName: "policeLocationAge"
                                            Layout.alignment: Qt.AlignVCenter
                                            visible: false
                                            text: locationBlock.presented ? root.formatAge(locationBlock.presented.updatedAt, false) : ""
                                            color: locationBlock.presented ? root.ageInk(locationBlock.presented.updatedAt) : root.cInkMuted
                                            font.pixelSize: root.pxMeta
                                            Layout.preferredWidth: root.ageColumnWidth
                                            Layout.minimumWidth: root.ageColumnWidth
                                            Layout.maximumWidth: root.ageColumnWidth
                                            horizontalAlignment: Text.AlignRight
                                        }
                                    }
                                }
                                }

                                MotionBlock {
                                    id: appearanceBlock
                                    width: parent.width
                                    source: (root.appearanceColumns.length || root.threatObj) ? true : null
                                Column {
                                    objectName: "policeAppearanceSection"
                                    width: parent.width
                                    spacing: 4
                                    Item {
                                        id: appearanceHeader
                                        objectName: "policeAppearanceHeader"
                                        width: parent.width
                                        implicitHeight: Math.max(18,metaMetrics.height,appearanceBadges.implicitHeight)
                                        HudCanvas {
                                            width: 18; height: 14
                                            anchors.left: parent.left
                                            anchors.verticalCenter: parent.verticalCenter
                                            onPaint: ctx => {
                                                ctx.translate(2,0)
                                                ctx.strokeStyle = root.cInkMuted; ctx.lineWidth = 1.2
                                                ctx.lineJoin = "round"; ctx.beginPath()
                                                ctx.moveTo(4, 2); ctx.lineTo(1, 5); ctx.lineTo(3, 7)
                                                ctx.lineTo(4, 6); ctx.lineTo(4, 12); ctx.lineTo(10, 12)
                                                ctx.lineTo(10, 6); ctx.lineTo(11, 7); ctx.lineTo(13, 5)
                                                ctx.lineTo(10, 2); ctx.quadraticCurveTo(7, 5, 4, 2); ctx.stroke()
                                            }
                                        }
                                        HudText {
                                            anchors.centerIn: parent
                                            width: Math.max(0,parent.width-2*Math.max(18,appearanceBadges.width)-14)
                                            elide: Text.ElideRight
                                            objectName: "policeAppearanceHeading"
                                            text: "警方掌握的外观"
                                            horizontalAlignment: Text.AlignHCenter
                                            color: root.cInkMuted
                                            font.pixelSize: root.pxMeta
                                        }
                                        RowLayout {
                                            id: appearanceBadges
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: 7
                                            Rectangle {
                                                objectName: "policeThreatChip"
                                                Layout.alignment: Qt.AlignVCenter
                                                baselineOffset: threatText.y + threatText.baselineOffset
                                                visible: threatPresence.shown
                                                FactPresence { id: threatPresence; source: root.threatObj }
                                                opacity: threatPresence.level * threatMotion.level
                                                FactMotion {
                                                    id: threatMotion
                                                    factKey: "threat"
                                                    available: threatPresence.content !== null
                                                    revision: JSON.stringify(threatPresence.content)
                                                }
                                                implicitWidth: threatText.implicitWidth + 12
                                                implicitHeight: root.chipHeight
                                                radius: root.radiusBadge
                                                color: root.threatConfirmed ? root.tintAlpha(root.wantedRed,0.20) : Qt.rgba(1,1,1,0.06)
                                                border.width: 1; border.color: root.threatConfirmed ? root.wantedRed : root.cPlateStroke
                                                HudText {
                                                    id: threatText
                                                    objectName: "policeThreatLabel"
                                                    anchors.centerIn: parent
                                                    text: threatPresence.content ? String(threatPresence.content.label) : ""
                                                    color: threatPresence.content ? root.factValueInk(threatPresence.content.updatedAt,false) : root.cInkSecondary
                                                    font.pixelSize: root.pxMeta
                                                }
                                            }
                                            Rectangle {
                                                objectName: "policeIdentityBadge"
                                                Layout.alignment: Qt.AlignVCenter
                                                baselineOffset: identityText.y + identityText.baselineOffset
                                                visible: root.identityInAppearanceHeader
                                                implicitWidth: identityText.implicitWidth + 10
                                                implicitHeight: root.smallBadgeHeight
                                                radius: root.radiusBadge
                                                color: Qt.rgba(1,1,1,0.06)
                                                border.width: 1; border.color: root.cPlateStroke
                                                HudText {
                                                    id: identityText
                                                    objectName: "policeIdentityLabel"
                                                    anchors.centerIn: parent
                                                    text: root.suspectsObj ? String(root.suspectsObj.label || "身份已确认")
                                                        : "身份已确认"
                                                    color: root.cInkSecondary
                                                    font.pixelSize: Math.max(11, root.pxMeta - 1)
                                                }
                                            }
                                        }
                                    }
                                    Item {
                                        id: peopleGrid
                                        objectName: "policePeopleGrid"
                                        width: parent.width
                                        readonly property int columns: Math.min(2,Math.max(1,root.appearanceColumns.length))
                                        readonly property real targetColWidth: (width-(columns-1)*24)/columns
                                        readonly property real rowHeight: (root.appearanceColumns.some(p => root.appearanceSubjectLabel(p).length) ? Math.ceil(metaMetrics.height)+2 : 0)
                                            + (root.clothingRowCount ? root.clothingRowCount*(root.clothingBandHeight("")+2)-2
                                                : root.appearanceColumns.length ? Math.ceil(clothingMetrics.height) : 0)
                                        height: root.appearanceColumns.length ? Math.ceil(root.appearanceColumns.length/columns)*(rowHeight+8)-8 : 0
                                        Repeater {
                                            model: peopleModel
                                            delegate: Item {
                                                id: personAppearance
                                                objectName: "policeAppearanceRow"
                                                required property var fact
                                                required property bool retiring
                                                required property int activeSlot
                                                readonly property var modelData: fact
                                                readonly property string subjectId: String(fact.subjectId || "unattributed")
                                                readonly property string columnKey: String(fact.columnKey)
                                                readonly property real updatedAt: fact.rows.length
                                                    ? Math.min(...fact.rows.map(r => r.updatedAt)) : Number(fact.updatedAt)
                                                DampedScalar { id: personX; target: (personAppearance.activeSlot%peopleGrid.columns)*(peopleGrid.targetColWidth+24); frozen: personAppearance.retiring }
                                                DampedScalar { id: personY; target: Math.floor(personAppearance.activeSlot/peopleGrid.columns)*(peopleGrid.rowHeight+8); frozen: personAppearance.retiring }
                                                DampedScalar { id: personW; target: peopleGrid.targetColWidth; frozen: personAppearance.retiring }
                                                x: personX.value
                                                y: personY.value
                                                width: personW.value
                                                height: personContent.implicitHeight
                                                FactPresence { id: personPresence; source: personAppearance.retiring ? null : personAppearance.fact; enterDelay: 40 }
                                                opacity: personPresence.level
                                                transform: Translate { x: (personAppearance.retiring ? 6 : 8)*(1-personPresence.level) }
                                                Timer {
                                                    interval: 90; running: personAppearance.retiring && !root.reducedMotion
                                                    onTriggered: root.finishPersonExit(personAppearance.columnKey)
                                                }
                                                Column {
                                                    id: personContent
                                                    // Text measures against its terminal column, while its
                                                    // centre follows the moving slot. Glyphs never scale.
                                                    width: personAppearance.retiring ? personAppearance.width : peopleGrid.targetColWidth
                                                    x: Math.round((personAppearance.width-width)/2)
                                                    spacing: 2
                                                    Item {
                                                        width: 0; height: 0
                                                        Rectangle {
                                                            objectName: "policePersonDivider"
                                                            visible: personAppearance.activeSlot%2 === 1
                                                            x: -12; width: 1; height: personAppearance.height; color: root.cDivider
                                                        }
                                                    }
                                                    RowLayout {
                                                        width: parent.width
                                                        visible: root.appearanceSubjectLabel(personAppearance.fact).length > 0
                                                        HudText {
                                                            objectName: "policeAppearanceSubject"
                                                            Layout.fillWidth: true; Layout.minimumWidth: 0
                                                            text: root.appearanceSubjectLabel(personAppearance.fact)
                                                            horizontalAlignment: Text.AlignHCenter
                                                            color: personAppearance.fact.dyeMarked === true || String(personAppearance.fact.marking || "").indexOf("染料") >= 0 ? root.dyeTitleInk(personAppearance.fact) : root.cInkSecondary
                                                            Accessible.description: text + (personAppearance.fact.dyeMarked === true ? "，染料包墨迹" : "")
                                                            font.pixelSize: root.pxMeta
                                                        }
                                                        HudText { objectName: "policeAppearanceAge"; visible: false; text: root.formatAge(personAppearance.updatedAt,false) }
                                                    }
                                                    HudText {
                                                        objectName: "policeAppearanceDescription"
                                                        width: parent.width; visible: !personAppearance.fact.rows.length && text.length > 0
                                                        text: root.appearanceText(personAppearance.fact)
                                                        horizontalAlignment: Text.AlignHCenter
                                                        color: root.factValueInk(personAppearance.updatedAt,false)
                                                        font.pixelSize: root.pxBody
                                                        elide: Text.ElideRight; wrapMode: Text.NoWrap
                                                    }
                                                    HudText { objectName: "policeAppearanceMarking"; visible: false; text: "" }
                                                    Item {
                                                        width: parent.width
                                                        id: garmentArea
                                                        objectName: "policeClothingArea"
                                                        height: personAppearance.fact.rows.length && root.clothingRowCount
                                                            ? root.clothingRowCount*(root.clothingBandHeight("")+2)-2 : 0
                                                        Repeater {
                                                            // Keys keep delegates stable; each person's
                                                            // reported garments share equal-height slots.
                                                            model: ["headgear","top","fullBody","bottom"]
                                                            delegate: Item {
                                                                id: garment
                                                                required property string modelData
                                                                readonly property var part: personAppearance.fact.rows.find(r => r.part === modelData) || null
                                                                readonly property string subjectId: personAppearance.subjectId
                                                                readonly property string partKey: modelData
                                                                objectName: "policeClothingRow"
                                                                DampedScalar {
                                                                    id: garmentY
                                                                    target: garment.part ? (personAppearance.fact.rows.findIndex(r => r.part === garment.partKey)+0.5)
                                                                        *garmentArea.height/personAppearance.fact.rows.length-garment.height/2 : 0
                                                                    frozen: personAppearance.retiring || !garment.part
                                                                }
                                                                y: garmentY.value
                                                                width: personContent.width; height: root.clothingBandHeight(modelData)
                                                                FactPresence { id: garmentPresence; source: garment.part }
                                                                visible: garmentPresence.shown
                                                                opacity: garmentPresence.level * garmentMotion.level
                                                                transform: Translate { y: garmentMotion.lift }
                                                                Rectangle { objectName: "policeClothingHighlight"; anchors.fill: parent; radius: 1; color: "white"; opacity: garmentMotion.highlight; z: -1 }
                                                                FactMotion {
                                                                    id: garmentMotion; factKey: "clothing:"+garment.subjectId+":"+garment.partKey
                                                                    available: garment.part !== null
                                                                    revision: garment.part ? JSON.stringify([garment.part.description,garment.part.colorKey,garment.part.updatedAt]) : ""
                                                                }
                                                                FactText {
                                                                    objectName: "policeClothingDescription"
                                                                    width: parent.width
                                                                    height: parent.height
                                                                    verticalAlignment: Text.AlignVCenter
                                                                    text: garmentPresence.content ? garmentPresence.content.description : ""
                                                                    horizontalAlignment: Text.AlignHCenter
                                                                    elide: Text.ElideRight; wrapMode: Text.NoWrap
                                                                    inkKey: "clothing:"+garment.subjectId+":"+garment.partKey
                                                                    targetInk: garmentPresence.content ? root.clothingInk(garmentPresence.content) : root.cInkPrimary
                                                                    font.pixelSize: root.pxBody
                                                                }
                                                                HudText { objectName: "policeClothingAge"; visible: false; text: garment.part ? root.formatAge(garment.part.updatedAt,false) : "" }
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
                            // --- ROW D: One height transition for the whole support region. ---
                            MotionBlock {
                                id: chipsSection
                                objectName: "policeSupportSection"
                                width: parent.width
                                bottomPadding: 3
                                source: root.showSuspectsChip || root.showDeploymentChip ? true : null
                                Column {
                                    id: supportList
                                    y: 7
                                    width: parent.width
                                    spacing: 6

                                    // General suspect chip (multiple / split / identified)
                                    Rectangle {
                                        objectName: "policeSuspectsChip"
                                        visible: root.showSuspectsChip && root.suspectsObj !== null
                                        opacity: suspectsMotion.level
                                        FactMotion {
                                            id: suspectsMotion
                                            factKey: "suspects"
                                            available: root.suspectsObj !== null
                                            revision: JSON.stringify(root.suspectsObj)
                                        }
                                        implicitWidth: susText.implicitWidth + 14
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        implicitHeight: root.chipHeight
                                        radius: root.radiusBadge
                                        color: Qt.rgba(1,1,1,0.06)
                                        border.width: 1
                                        border.color: Qt.rgba(1,1,1,0.24)
                                        HudText {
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
                                            font.pixelSize: root.pxMeta
                                        }
                                    }

                                    Item {
                                        id: supportUnits
                                        width: parent.width
                                        readonly property real spacing: 6
                                        // Fill the row between the card's equal content insets.
                                        readonly property int columns: Math.min(2,Math.max(1,root.deploymentItems.length))
                                        readonly property real unitWidth: (width-(columns-1)*spacing)/columns
                                        height: root.deploymentItems.length ? Math.ceil(root.deploymentItems.length/columns)*(root.chipHeight+spacing)-spacing : 0
                                        Repeater {
                                            model: deploymentModel
                                            delegate: Rectangle {
                                                id: depChip
                                                required property var fact
                                                required property bool retiring
                                                required property int activeSlot
                                                DampedScalar { id: unitX; target: (depChip.activeSlot%supportUnits.columns)*(supportUnits.unitWidth+supportUnits.spacing); frozen: depChip.retiring }
                                                DampedScalar { id: unitY; target: Math.floor(depChip.activeSlot/supportUnits.columns)*(root.chipHeight+supportUnits.spacing); frozen: depChip.retiring }
                                                DampedScalar { id: unitW; target: supportUnits.unitWidth; frozen: depChip.retiring }
                                                x: unitX.value
                                                y: unitY.value
                                                readonly property var modelData: fact
                                                property real arrivalGlow: 0
                                                FactPresence { id: deploymentPresence; source: depChip.retiring ? null : depChip.fact }
                                                opacity: root.supportTransitionActive && root.supportNotice && root.supportNotice.unit === modelData.unit
                                                    ? root.supportTransitionProgress : deploymentPresence.level
                                                transform: Translate { x: depChip.retiring ? 0 : 6*(1-deploymentPresence.level); y: deploymentPresence.lift }
                                                function emphasizeArrival() {
                                                    if (st === "on_scene" && !root.reducedMotion) {
                                                        arrivalPulse.stop(); arrivalGlow = 1; arrivalPulse.start()
                                                    }
                                                }
                                                Component.onCompleted: emphasizeArrival()
                                                onStChanged: emphasizeArrival()
                                                NumberAnimation { id: arrivalPulse; target: depChip; property: "arrivalGlow"; to: 0; duration: root.dur(220); easing.type: Easing.OutCubic }
                                                Connections {
                                                    target: root
                                                    function onReducedMotionChanged() { if (root.reducedMotion) { arrivalPulse.stop(); depChip.arrivalGlow = 0 } }
                                                }
                                                Timer {
                                                    interval: 90; running: depChip.retiring && !root.reducedMotion
                                                    onTriggered: root.finishDeploymentExit(depChip.modelData.unit)
                                                }
                                                FactMotion {
                                                    id: deploymentMotion
                                                    factKey: "deployment:" + depChip.modelData.unit
                                                    revision: JSON.stringify([depChip.modelData.stage, depChip.modelData.label,
                                                        depChip.modelData.updatedAt])
                                                }
                                                objectName: "policeDeploymentChip"
                                                readonly property string st: String(modelData.stage)
                                                readonly property string phase: root.supportPhase(st,modelData.unit,modelData.direction)
                                                readonly property bool urgent: phase === "on_scene"
                                                readonly property bool fresh: root.isFreshEnough(modelData.updatedAt)
                                                readonly property bool mobilizing: phase === "incoming"
                                                readonly property bool inactive: ["unavailable","withdrawn","leaving"].indexOf(phase) >= 0
                                                implicitWidth: supportUnits.unitWidth
                                                width: unitW.value
                                                implicitHeight: root.chipHeight
                                                radius: root.radiusBadge
                                                ToneTransition {
                                                    id: chipFill
                                                    targetColor: depChip.urgent ? root.tintAlpha(root.wantedRed,depChip.fresh ? 0.18 : 0.09)
                                                        : depChip.mobilizing ? Qt.rgba(1,1,1,0.06) : Qt.rgba(1,1,1,0.05)
                                                }
                                                ToneTransition {
                                                    id: chipBorder
                                                    targetColor: depChip.urgent ? root.tintAlpha(root.supportAlertInk,depChip.fresh ? 0.90 : 0.50)
                                                        : depChip.mobilizing ? Qt.rgba(1,1,1,depChip.fresh ? 0.36 : 0.20) : root.cPlateStroke
                                                }
                                                color: chipFill.value
                                                border.width: 1
                                                border.color: chipBorder.value
                                                Rectangle {
                                                    anchors.fill: parent; color: root.tintAlpha(root.supportAlertInk,0.08*depChip.arrivalGlow)
                                                    radius: parent.radius; border.width: 1
                                                    border.color: root.tintAlpha(root.supportAlertInk,0.35*depChip.arrivalGlow)
                                                }
                                                RowLayout {
                                                    id: depRow
                                                    objectName: "policeDeploymentContent"
                                                    opacity: deploymentMotion.level
                                                    transform: Translate { y: deploymentMotion.lift }
                                                    anchors.centerIn: parent
                                                    anchors.alignWhenCentered: false
                                                    width: Math.max(0,Math.min(depChip.retiring ? depChip.width-14 : supportUnits.unitWidth-14,
                                                        depLabel.implicitWidth+19))
                                                    spacing: 5
                                                    HudText {
                                                        Layout.alignment: Qt.AlignVCenter
                                                        Layout.preferredWidth: 14
                                                        Layout.minimumWidth: 14
                                                        Layout.maximumWidth: 14
                                                        horizontalAlignment: Text.AlignHCenter
                                                        text: root.stageGlyph(depChip.st,depChip.modelData.unit,depChip.modelData.direction)
                                                        color: depChip.urgent ? root.supportAlertInk
                                                            : depChip.mobilizing ? root.cInkSecondary : depChip.inactive ? root.cInkMuted : root.cInkSecondary
                                                        font.pixelSize: root.pxMeta
                                                    }
                                                    HudText {
                                                        id: depLabel
                                                        objectName: "policeDeploymentLabel"
                                                        Layout.alignment: Qt.AlignVCenter
                                                        Layout.fillWidth: true
                                                        Layout.minimumWidth: 0
                                                        text: root.stageLabel(depChip.modelData)
                                                        color: root.factValueInk(depChip.modelData.updatedAt, false)
                                                        elide: Text.ElideRight
                                                        font.pixelSize: root.pxMeta
                                                    }
                                                    HudText {
                                                        objectName: "policeDeploymentTime"
                                                        Layout.alignment: Qt.AlignVCenter
                                                        visible: false
                                                        text: root.formatAge(depChip.modelData.updatedAt, true)
                                                        color: root.ageInk(depChip.modelData.updatedAt)
                                                        font.pixelSize: Math.max(11, root.pxMeta - 1)
                                                        Layout.preferredWidth: root.chipAgeColumnWidth
                                                        Layout.minimumWidth: root.chipAgeColumnWidth
                                                        Layout.maximumWidth: root.chipAgeColumnWidth
                                                        horizontalAlignment: Text.AlignRight
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        HudCanvas {
                            objectName: "policeStatusOutline"
                            anchors.fill: parent
                            readonly property bool dashed: root.wantedOutline
                            readonly property color strokeColor: root.cFrameStroke
                            readonly property real strokeWidth: root.statusOutlineWidth
                            readonly property real cornerRadius: root.statusCornerRadius
                            antialiasing: true
                            z: 5
                            onDashedChanged: requestPaint()
                            onStrokeColorChanged: requestPaint()
                            onStrokeWidthChanged: requestPaint()
                            onCornerRadiusChanged: requestPaint()
                            onPaint: ctx => {
                                if (width <= 2.1 && height <= 2.1) {
                                    ctx.fillStyle = strokeColor
                                    ctx.beginPath(); ctx.arc(width/2,height/2,Math.min(width,height)/2,0,Math.PI*2); ctx.fill()
                                    return
                                }
                                const inset = strokeWidth/2
                                const left = inset, top = inset, right = width-inset, bottom = height-inset
                                const r = Math.max(0,Math.min(cornerRadius-inset,(right-left)/2,(bottom-top)/2))
                                ctx.strokeStyle = strokeColor
                                ctx.lineWidth = strokeWidth
                                ctx.lineCap = "butt"
                                ctx.lineJoin = "round"
                                ctx.setLineDash(dashed ? [6,4] : [])
                                ctx.beginPath()
                                ctx.moveTo(left+r,top)
                                ctx.lineTo(right-r,top)
                                ctx.arc(right-r,top+r,r,-Math.PI/2,0)
                                ctx.lineTo(right,bottom-r)
                                ctx.arc(right-r,bottom-r,r,0,Math.PI/2)
                                ctx.lineTo(left+r,bottom)
                                ctx.arc(left+r,bottom-r,r,Math.PI/2,Math.PI)
                                ctx.lineTo(left,top+r)
                                ctx.arc(left+r,top+r,r,Math.PI,Math.PI*1.5)
                                ctx.closePath()
                                ctx.stroke()
                            }
                        }

                    }
                }

                // ===============================================================
                // 2. TRANSIENT MAJOR-EVENT BANNER (Auto-clears, never squats HUD)
                // ===============================================================
                Item {
                    id: majorEventWrapper
                    objectName: "policeMajorEvent"
                    x: root.bottomRight ? policeStack.width-width : 0
                    y: root.bottomRight ? topCaptionHost.height : statusSlot.height
                    width: statusWrapper.width
                    height: majorH.value
                    visible: height > 0 || majorPresence.shown
                    SidePresence { id: majorPresence; revealReady: majorEventWrapper.height+0.5 >= majorEventCard.nominalHeight+8 }
                    DampedScalar {
                        id: majorH
                        target: majorPresence.shown || root.supportTransitionActive ? majorEventCard.nominalHeight+8 : 0
                        deferred: root.geometryHolding && target < value
                        settleHidden: (!statusPresence.shown || statusPresence.entering)
                            && (!captionBoxTop.shown || root.captionOutsideStack || captionBoxTop.entering)
                    }

                    Rectangle {
                        id: majorEventCard
                        objectName: "policeSupportNoticeFrame"
                        readonly property bool videoCover: majorEventWrapper.visible && majorEventWrapper.opacity > 0.01
                        readonly property bool passiveVideoCover: true
                        readonly property real coverRadius: radius

                        // One progress drives the notice exit and the incoming chip.
                        readonly property real revealProgress: root.supportTransitionActive
                            ? 1-root.supportTransitionProgress : majorPresence.progress
                        readonly property bool isRadioReport: majorPresence.content !== null && majorPresence.content.kind === "radio_report"
                        readonly property bool isCritical: false
                        readonly property real remainFrac: majorPresence.content !== null
                            ? Math.max(0, Math.min(1, 1 - root.ageSec(majorPresence.content.updatedAt) / Math.max(1, 2)))
                            : 0

                        readonly property real nominalHeight: Math.ceil(majorRow.implicitHeight + 12)
                        x: root.statusAlignRight ? majorEventWrapper.width-width : 0
                        y: (root.bottomRight ? 0 : 8)+(nominalHeight-height)/2
                        visible: majorPresence.shown
                        width: root.revealWidth(majorEventWrapper.width,majorEventCard.revealProgress)
                        height: root.revealHeight(nominalHeight,majorEventCard.revealProgress)
                        radius: root.radiusPanel
                        color: isCritical ? root.cDangerBg : isRadioReport ? root.cPlateBg : root.cWarnBg
                        border.width: 1
                        border.color: isCritical ? root.wantedRed : isRadioReport ? root.cPlateStroke : root.cPlateStroke
                        clip: true

                        RowLayout {
                            id: majorRow
                            layoutDirection: root.statusMirrored ? Qt.RightToLeft : Qt.LeftToRight
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 10
                            width: Math.max(0,majorEventWrapper.width-20)
                            spacing: 7

                            HudText {
                                text: majorPresence.content ? root.stageGlyph(majorPresence.content.stage,majorPresence.content.unit,majorPresence.content.direction) : ""
                                color: majorEventCard.isCritical ? root.wantedRed : root.cInkSecondary
                                font.pixelSize: root.pxBody
                            }

                            HudText {
                                Layout.fillWidth: true
                                text: majorPresence.content ? root.stageLabel(majorPresence.content) : ""
                                horizontalAlignment: Text.AlignHCenter
                                color: root.cInkPrimary
                                font.pixelSize: root.pxBody
                                elide: Text.ElideRight
                            }

                            HudText {
                                visible: true
                                text: majorPresence.content && majorPresence.content.unit === "路障" ? "路障" : "支援"
                                color: majorEventCard.isCritical ? root.cInkSecondary : root.cInkSecondary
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
                // 3. POLICE RADIO CAPTION STRIP (Above status at bottom-right)
                //    Left-aligned + width-stabilized for tentative fingerprint candidates.
                // ===============================================================
                Item {
                    id: topCaptionHost
                    objectName: "policeCaptionHost"
                    x: root.bottomRight ? policeStack.width-width : 0
                    y: root.bottomRight ? 0 : statusSlot.height+majorEventWrapper.height
                    visible: !root.captionOutsideStack
                    DampedScalar { id: captionGap; target: statusPresence.shown || majorPresence.shown ? 8 : 0 }
                    width: root.captionOutsideStack ? 0 : captionBoxTop.width
                    height: !root.captionOutsideStack && captionBoxTop.shown ? captionBoxTop.height+captionGap.value : 0
                }
            }

            // Keep the same instances when top entertainment subtitles
            // move the police stack above the native dialogue band.
            PoliceCaptionStack {
                id: captionBoxTop
                objectName: root.radioPlacement ? "customPoliceRadio"
                    : root.relocateCaptionAboveNative ? "policeFallbackCaption" : "policeCaptionStack"
                active: root.captionVisible
                x: root.radioPlacement ? root.radioPlacement.x*videoStage.width
                    : !root.captionOutsideStack ? policeStack.x+topCaptionHost.x
                    : root.radioAlignRight ? videoStage.width-videoStage.marginX-width : videoStage.marginX
                y: {
                    if (root.radioPlacement) return root.radioPlacement.y*videoStage.height
                        + (root.radioAnchoredBelow ? (fullHeight-height)*scale : 0)
                    if (!root.captionOutsideStack)
                        return policeStack.y+topCaptionHost.y+(root.bottomRight ? 0 : captionGap.value)
                    if (root.relocateCaptionAboveNative)
                        return videoStage.height-Math.round(Math.max(videoStage.height * 0.255,
                            (root.hudScale > 0 ? root.bottomInset/root.hudScale : 0) + 20))-height
                    if (root.radioPosition === "aboveMinimap") return videoStage.bottomEdge(root.aboveMinimapMargin)-height
                    if (root.radioPosition === "bottomRight") return videoStage.bottomEdge(root.hudBottomMargin)-height
                    if (root.radioPosition === "belowWanted") return Math.max(videoStage.marginY,root.belowWantedOffset)
                    return videoStage.marginY
                }
                scale: root.radioPlacement ? root.radioPlacement.scale : 1
                transformOrigin: Item.TopLeft
                minWidth: root.captionMinWidth
                maxWidth: videoStage.captionMaxWidth
            }
        }
    }

    // =======================================================================
    // Reusable internal Police Radio Caption Plate (anti-jitter left-aligned)
    // =======================================================================
    component PoliceCaptionStack: Item {
        id: group
        property bool active: false
        property real minWidth: root.captionMinWidth
        property real maxWidth: root.captionWidthLimit
        property bool ready: false
        property var ordered: []
        readonly property var slots: [first, second, third]
        readonly property bool shown: slots.some(slot => slot.shown)
        readonly property bool entering: slots.every(slot => !slot.shown || slot.entering)
        width: Math.max(minWidth, ...slots.map(slot => slot.shown ? slot.width : 0))
        height: {
            const shownSlots = ordered.filter(slot => slot.shown)
            return shownSlots.reduce((height, slot, i) =>
                height + slot.rowSpace + (i < shownSlots.length-1 ? slot.rowGap : 0), 0)
        }
        readonly property real fullHeight: {
            const shownSlots = ordered.filter(slot => slot.shown)
            return shownSlots.reduce((height, slot, i) => height+slot.height+(i < shownSlots.length-1 ? 8 : 0), 0)
        }
        visible: shown
        function rowY(slot) {
            let y = 0
            for (const previous of ordered) {
                if (previous === slot) break
                y += previous.rowSpace + previous.rowGap
            }
            // The newest row stays closest to the screen anchor in both corners.
            return root.radioMirrored ? height-y-slot.rowSpace : y
        }
        function sync() {
            if (!ready) return
            const incoming = active ? root.visibleCaptionInputs : []
            const keys = incoming.map(value => root.captionKey(value))
            for (const slot of slots) {
                const index = keys.indexOf(slot.assignedKey)
                slot.inputCaption = index < 0 ? null : incoming[index]
                if (index < 0 && !slot.shown) slot.assignedKey = ""
            }
            const next = []
            for (let i=0; i<keys.length; ++i) {
                let slot = slots.find(slot => slot.assignedKey === keys[i])
                if (!slot) {
                    slot = slots.find(slot => !slot.shown && !slot.assignedKey)
                    if (!slot) {
                        // Three physical rows: make room immediately on overflow.
                        // A survivor keeps its own plate and ticker.
                        slot = ordered.slice().reverse().find(slot => !slot.inputCaption)
                        slot.drop()
                    }
                    slot.assignedKey = keys[i]
                    slot.inputCaption = incoming[i]
                }
                next.push(slot)
            }
            // Hold a retiring row in place while it retracts. Its remaining
            // height drives the movement of its neighbours without overlap.
            for (let i=0; i<ordered.length; ++i) {
                const slot = ordered[i]
                if (slot.shown && !slot.inputCaption) next.splice(Math.min(i,next.length),0,slot)
            }
            ordered = next
        }
        onActiveChanged: Qt.callLater(sync)
        Connections { target: root; function onVisibleCaptionInputsChanged() { Qt.callLater(group.sync) } }
        Component.onCompleted: { ready=true; Qt.callLater(sync) }
        StackPlate { id: first; stack: group }
        StackPlate { id: second; stack: group }
        StackPlate { id: third; stack: group }
    }

    component StackPlate: PoliceCaptionPlate {
        id: row
        required property PoliceCaptionStack stack
        x: root.radioAlignRight ? stack.width-width : 0
        y: stack.rowY(row) + (root.radioAnchoredBelow ? rowSpace-height : 0)
        active: inputCaption !== null
        minWidth: stack.minWidth
        maxWidth: stack.maxWidth
    }

    component PoliceCaptionPlate: Item {
        id: plate
        objectName: "policeCaptionPlate"
        property bool active: false
        property var inputCaption: null
        property string assignedKey: ""
        property real minWidth: root.captionMinWidth
        property real maxWidth: root.captionWidthLimit
        property bool ready: false
        property var presented: ({text:"", role:"", label:"", sourceText:"", showEnglish:false, provisional:false, richHtml:"", key:""})
        property var pending: null
        property string switchPhase: "idle"
        property bool roleSwitch: false
        property real fadeStartedAt: 0
        property int enterMs: 140
        property real bodyLevel: 1
        property real bodyShiftX: 0
        property real badgeLevel: 1
        property real badgeShiftY: 0
        property real channelPulse: 0
        property real iconPulse: 0
        readonly property bool shown: platePresence.shown
        readonly property bool entering: platePresence.entering
        readonly property real visibilityLevel: platePresence.progress
        readonly property real rowSpace: shown ? root.revealHeight(height,visibilityLevel) : 0
        readonly property real rowGap: shown ? 8*Math.min(1,visibilityLevel/0.36) : 0
        function drop() {
            inputCaption = null
            assignedKey = ""
            platePresence.dismiss()
        }
        SidePresence {
            id: platePresence
            active: plate.active
            onRetired: plate.clearPresentation()
        }
        property real layoutWidth: minWidth
        property real frameWidth: minWidth
        property real frameHeight: 32
        property real frameWidthTarget: minWidth
        property real frameHeightTarget: 32
        property bool instantSize: true
        readonly property string badgeText: presented.label || ""
        readonly property int horizontalPadding: 12
        readonly property real badgeReserve: Math.ceil(Math.max(speakerMetrics.advanceWidth("调度中心"),speakerMetrics.advanceWidth("空中支援")))+24
        readonly property color channelInk: presented.role === "dispatcher" ? "#E9E0C6"
            : presented.role === "officer" ? "#91B6DF" : presented.role === "air_dispatch" ? "#7FC7D0"
            : presented.role === "military" ? "#AFC49B"
            : presented.role === "air_unit" ? "#96CEDB" : "#BEC4CA"
        FontMetrics { id: speakerMetrics; font.family: root.uiFont; font.pixelSize: Math.max(11,root.pxMeta-1); font.weight: Font.Medium }
        ToneTransition { id: channelTone; targetColor: plate.channelInk; durationMs: 140 }

        function snapshot() {
            const c = inputCaption || {}, text = root.captionPlain(c), role = root.captionRole(c)
            const label = root.captionLabel(role)
            const provisional = c.provisional === true
            let richHtml = root.escapeHtml(text)
            if (provisional) richHtml = c.stableText || c.provisionalText
                ? "<font color=\""+root.cInkPrimary+"\">"+root.escapeHtml(c.stableText || "")+"</font><font color=\""+root.cInkProvisional+"\">"+root.escapeHtml(c.provisionalText || "")+"</font>"
                : "<font color=\""+root.cInkProvisional+"\">"+root.escapeHtml(text)+"</font>"
            const value = {text:text,role:role,label:label,sourceText:String(c.sourceText || ""),
                showEnglish:(root.showSourceText || c.showEnglish === true) && !!c.sourceText,
                provisional:provisional,richHtml:richHtml,identity:root.captionKey(c)}
            value.key = JSON.stringify([value.identity,text,role,value.sourceText,value.showEnglish,provisional])
            return value
        }
        function singleLine(text) {
            return String(text || "").replace(/[\r\n\u2028\u2029]+/g," ")
        }
        FontMetrics { id: chineseCaptionMetrics; font.family: root.uiFont; font.pixelSize: root.pxCaption; font.weight: Font.Medium }
        FontMetrics { id: englishCaptionMetrics; font.family: root.englishFont; font.pixelSize: root.pxCaption; font.weight: Font.Medium }
        FontMetrics { id: sourceMetrics; font.family: root.englishFont; font.pixelSize: root.pxSource; font.weight: Font.Medium }
        function measureWidth(value) {
            const metrics = root.captionFont(value.text) === root.uiFont ? chineseCaptionMetrics : englishCaptionMetrics
            const textWidth = Math.max(metrics.advanceWidth(singleLine(value.text)),
                value.showEnglish ? sourceMetrics.advanceWidth(singleLine(value.sourceText)) : 0)
            return Math.ceil(Math.min(maxWidth,Math.max(minWidth,
                textWidth+badgeReserve+34)))
        }
        function fitWidth() {
            if (!ready || !active || !presented.text) return
            layoutWidth = Math.max(minWidth,measureWidth(presented))
            Qt.callLater(resizeFrame)
        }
        onMinWidthChanged: Qt.callLater(fitWidth)
        onMaxWidthChanged: Qt.callLater(fitWidth)
        function stopContentMotion() {
            bodyOut.stop(); bodyIn.stop(); badgeOut.stop(); badgeIn.stop()
            channelFlash.stop(); iconFlash.stop()
        }
        function clearPresentation() {
            stopContentMotion(); widthMorph.stop(); heightMorph.stop()
            pending = null; switchPhase = "idle"
            bodyLevel = 1; bodyShiftX = 0; badgeLevel = 1; badgeShiftY = 0
            channelPulse = 0; iconPulse = 0
            presented = {text:"",role:"",label:"",sourceText:"",showEnglish:false,provisional:false,richHtml:"",key:""}
        }
        function resizeFrame() {
            if (!ready || !active || switchPhase === "out") return
            const w = measureWidth(presented), h = Math.ceil(captionRow.implicitHeight+16)
            if (root.reducedMotion || instantSize) {
                widthMorph.stop(); heightMorph.stop()
                frameWidthTarget = w; frameHeightTarget = h
                frameWidth = w; frameHeight = h
            } else {
                if (frameWidthTarget !== w || (!widthMorph.running && Math.abs(frameWidth-w) > 0.01)) { widthMorph.stop(); frameWidthTarget = w; widthMorph.to = w; widthMorph.restart() }
                if (frameHeightTarget !== h || (!heightMorph.running && Math.abs(frameHeight-h) > 0.01)) { heightMorph.stop(); frameHeightTarget = h; heightMorph.to = h; heightMorph.restart() }
            }
        }
        function settle(value,animate,changedRole) {
            badgeOut.stop()
            const first = !presented.text
            const continuingCandidate = value.provisional && presented.provisional && value.role === presented.role
            const newWidth = measureWidth(value)
            const candidateWidth = Math.min(maxWidth,Math.ceil(newWidth/48)*48)
            const oldWidth = layoutWidth
            presented = value; pending = null
            layoutWidth = value.provisional ? Math.max(continuingCandidate ? oldWidth : 0,candidateWidth) : Math.max(minWidth,newWidth)
            roleSwitch = changedRole
            enterMs = changedRole ? 140 : 120
            instantSize = !animate && (!value.provisional || first)
            switchPhase = animate ? "in" : "idle"
            if (animate) {
                bodyLevel = 0; bodyShiftX = (root.radioAlignRight ? 1 : -1)*(changedRole ? 6 : 4)
                bodyIn.restart()
                if (changedRole) {
                    badgeIn.stop(); badgeLevel = 0; badgeShiftY = root.radioMirrored ? -5 : 5
                    badgeIn.restart(); channelFlash.restart()
                }
                iconFlash.restart()
            } else {
                stopContentMotion()
                bodyLevel = 1; bodyShiftX = 0; badgeLevel = 1; badgeShiftY = 0
                channelPulse = 0; iconPulse = 0
            }
            Qt.callLater(resizeFrame)
        }
        function commitPending() {
            if (!active || !pending) return
            settle(pending,!root.reducedMotion,pending.role !== presented.role)
        }
        function receiveCaption() {
            if (!ready) return
            if (!active || !inputCaption) return
            const value = snapshot()
            if (value.key === presented.key) {
                if (switchPhase === "out") { stopContentMotion(); pending = null; switchPhase = "idle"; bodyLevel = 1; bodyShiftX = 0; badgeLevel = 1; badgeShiftY = 0; Qt.callLater(resizeFrame) }
                return
            }
            if (root.reducedMotion || value.provisional || !presented.text) {
                settle(value,false,value.role !== presented.role)
                return
            }
            if (pending && value.key === pending.key) return
            pending = value
            const changedRole = value.role !== presented.role
            roleSwitch = changedRole
            if (switchPhase !== "out") {
                bodyIn.stop(); bodyOut.stop(); widthMorph.stop(); heightMorph.stop()
                switchPhase = "out"; fadeStartedAt = Date.now()
                bodyOut.restart()
            }
            if (changedRole && !badgeOut.running) {
                badgeIn.stop(); badgeOut.duration = Math.max(1,60-(Date.now()-fadeStartedAt)); badgeOut.restart()
            }
            if (!changedRole && badgeOut.running) { badgeOut.stop(); badgeLevel = 1; badgeShiftY = 0 }
        }
        function finishMotionNow() {
            if (!active) { clearPresentation(); return }
            const value = snapshot()
            if (value.key !== presented.key) { settle(value,false,false); return }
            stopContentMotion(); pending = null; switchPhase = "idle"
            bodyLevel = 1; bodyShiftX = 0; badgeLevel = 1; badgeShiftY = 0
            channelPulse = 0; iconPulse = 0; instantSize = true
            resizeFrame()
        }

        NumberAnimation { id: bodyOut; target: plate; property: "bodyLevel"; to: 0; duration: 60; onFinished: plate.commitPending() }
        NumberAnimation { id: badgeOut; target: plate; property: "badgeLevel"; to: 0; duration: 60 }
        ParallelAnimation {
            id: bodyIn
            NumberAnimation { target: plate; property: "bodyLevel"; to: 1; duration: plate.enterMs; easing.type: Easing.OutCubic }
            NumberAnimation { target: plate; property: "bodyShiftX"; to: 0; duration: plate.enterMs; easing.type: Easing.OutCubic }
            onFinished: { if (plate.switchPhase === "in") plate.switchPhase = "idle" }
        }
        ParallelAnimation {
            id: badgeIn
            NumberAnimation { target: plate; property: "badgeLevel"; to: 1; duration: 140; easing.type: Easing.OutCubic }
            NumberAnimation { target: plate; property: "badgeShiftY"; to: 0; duration: 140; easing.type: Easing.OutCubic }
        }
        NumberAnimation { id: channelFlash; target: plate; property: "channelPulse"; from: 1; to: 0; duration: 140; easing.type: Easing.OutCubic }
        NumberAnimation { id: iconFlash; target: plate; property: "iconPulse"; from: 1; to: 0; duration: 140; easing.type: Easing.OutCubic }
        NumberAnimation { id: widthMorph; target: plate; property: "frameWidth"; duration: plate.enterMs; easing.type: Easing.OutCubic }
        NumberAnimation { id: heightMorph; target: plate; property: "frameHeight"; duration: plate.enterMs; easing.type: Easing.OutCubic }
        Connections {
            target: root
            function onShowSourceTextChanged() { Qt.callLater(plate.receiveCaption) }
            function onUiFontChanged() { Qt.callLater(plate.fitWidth) }
            function onEnglishFontChanged() { Qt.callLater(plate.fitWidth) }
            function onReducedMotionChanged() {
                if (root.reducedMotion) {
                    plate.finishMotionNow()
                }
            }
        }
        onInputCaptionChanged: Qt.callLater(receiveCaption)
        onActiveChanged: {
            if (!ready) return
            if (active) Qt.callLater(receiveCaption)
            else { stopContentMotion(); pending = null; switchPhase = "idle" }
        }
        Component.onCompleted: { ready = true; Qt.callLater(receiveCaption) }
        width: Math.min(maxWidth,Math.max(minWidth,frameWidth))
        height: Math.ceil(frameHeight)
        visible: shown

        Rectangle {
            id: bgRect
            objectName: "policeCaptionSurface"
            readonly property bool videoCover: plate.visible && plate.opacity > 0.01
            readonly property bool passiveVideoCover: true
            readonly property real coverRadius: radius

            x: root.radioAlignRight ? plate.width-width : 0
            y: root.radioAnchoredBelow ? plate.height-height : 0
            width: root.revealWidth(plate.width,platePresence.progress)
            height: plate.rowSpace
            radius: root.captionCornerRadius
            color: root.cCaptionBg
            border.width: 0
            clip: true

            // Keep the channel rail on the same edge as the expanding frame.
            Rectangle {
                x: root.radioAlignRight ? parent.width-width : 0
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 3
                objectName: "policeCaptionChannelRail"
                anchors.topMargin: root.captionCornerRadius
                anchors.bottomMargin: root.captionCornerRadius
                color: plate.presented.provisional ? root.cRadioDraft : channelTone.value
                opacity: 0.72 + 0.28*plate.channelPulse
            }

            RowLayout {
                id: captionRow
                layoutDirection: root.radioMirrored ? Qt.RightToLeft : Qt.LeftToRight
                anchors.left: parent.left
                width: Math.max(0,plate.layoutWidth-2*plate.horizontalPadding)
                height: implicitHeight
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: plate.horizontalPadding-bgRect.x
                onImplicitHeightChanged: Qt.callLater(plate.resizeFrame)
                spacing: 9

                // Radio channel identity tag (clearly marks Police Radio vs NPC dialogue)
                Item {
                    id: badgeCol
                    objectName: "policeCaptionIdentityLayer"
                    opacity: plate.badgeLevel
                    transform: Translate { y: plate.badgeShiftY }
                    visible: !!plate.presented.text
                    Layout.preferredWidth: plate.badgeReserve
                    Layout.minimumWidth: plate.badgeReserve
                    Layout.maximumWidth: plate.badgeReserve
                    implicitHeight: channelBadge.implicitHeight + (badgeNote.visible ? 2*(badgeNote.implicitHeight+2) : 0)
                    Layout.alignment: Qt.AlignVCenter
                    // Center the badge itself; its page/draft note stays below.

                    Rectangle {
                        id: channelBadge
                        objectName: "policeCaptionBadge"
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: speakerContent.width + 8
                        implicitHeight: Math.ceil(speakerContent.height + 8)
                        radius: root.radiusBadge
                        color: root.tintAlpha(plate.channelInk,plate.presented.provisional ? 0.04 : 0.07+0.10*plate.channelPulse)
                        border.width: 1
                        border.color: root.tintAlpha(plate.channelInk,0.30+0.35*plate.channelPulse)

                        Item {
                            id: speakerContent
                            objectName: "policeCaptionSpeakerContent"
                            anchors.centerIn: parent
                            width: 16 + captionBadgeLabel.implicitWidth
                            height: Math.max(12, captionBadgeLabel.inkHeight)

                            HudCanvas {
                                objectName: "policeCaptionSpeakerIcon"
                                x: 0
                                anchors.verticalCenter: parent.verticalCenter
                                width: 12; height: 12
                                property string speakerRole: plate.presented.role
                                property color ink: plate.channelInk
                                opacity: 0.78+0.22*plate.iconPulse
                                onSpeakerRoleChanged: requestPaint()
                                onInkChanged: requestPaint()
                                onPaint: ctx => {
                                    ctx.strokeStyle = ink; ctx.fillStyle = ink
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
                                    } else if (speakerRole === "air_dispatch") {
                                        ctx.beginPath(); ctx.moveTo(1.5,3); ctx.lineTo(10.5,3); ctx.moveTo(6,1.5); ctx.lineTo(6,9); ctx.stroke()
                                        ctx.beginPath(); ctx.moveTo(2,10.5); ctx.lineTo(6,8.5); ctx.lineTo(10,10.5); ctx.stroke()
                                    } else if (speakerRole === "air_unit") {
                                        ctx.beginPath()
                                        ctx.moveTo(6,1); ctx.lineTo(7.1,4.2); ctx.lineTo(10.9,7.4)
                                        ctx.lineTo(10.9,8.6); ctx.lineTo(7,7.1); ctx.lineTo(7,9.3)
                                        ctx.lineTo(8.4,10.6); ctx.lineTo(8.4,11.1); ctx.lineTo(6,10.5)
                                        ctx.lineTo(3.6,11.1); ctx.lineTo(3.6,10.6); ctx.lineTo(5,9.3)
                                        ctx.lineTo(5,7.1); ctx.lineTo(1.1,8.6); ctx.lineTo(1.1,7.4)
                                        ctx.lineTo(4.9,4.2); ctx.closePath(); ctx.fill()
                                    } else if (speakerRole === "military") {
                                        ctx.beginPath()
                                        ctx.moveTo(1.8,2.4); ctx.lineTo(10.2,2.4); ctx.lineTo(10.2,6.3)
                                        ctx.lineTo(6,10.6); ctx.lineTo(1.8,6.3); ctx.closePath(); ctx.stroke()
                                        ctx.beginPath()
                                        ctx.moveTo(3.8,6.6); ctx.lineTo(6,4.5); ctx.lineTo(8.2,6.6); ctx.stroke()
                                    } else {
                                        ctx.fillRect(2,6,1.5,5); ctx.fillRect(5,1,1.5,10); ctx.fillRect(8,4,1.5,7)
                                    }
                                }
                            }

                            HudText {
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
                                color: plate.presented.provisional ? root.cInkMuted : plate.channelInk
                                font.pixelSize: Math.max(11, root.pxMeta - 1)
                            }
                        }
                    }

                    HudText {
                        id: badgeNote
                        visible: plate.presented.provisional
                        anchors.top: channelBadge.bottom
                        anchors.topMargin: 2
                        anchors.horizontalCenter: channelBadge.horizontalCenter
                        text: "暂定"
                        color: root.cInkMuted
                        font.pixelSize: 11
                    }
                }

                // Left-anchored text block: confirmed prefix never moves horizontally!
                Column {
                    objectName: "policeCaptionBodyLayer"
                    opacity: plate.bodyLevel
                    transform: Translate { x: plate.bodyShiftX }
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 3

                    DispatchTicker {
                        objectName: "policeCaptionPrimaryTicker"
                        alignShortRight: root.radioMirrored
                        layoutSettled: !widthMorph.running && !heightMorph.running
                        width: parent.width
                        text: plate.singleLine(plate.presented.text)
                        richText: plate.presented.provisional ? plate.singleLine(plate.presented.richHtml) : root.escapeHtml(text)
                        textObjectName: "policeCaptionPrimaryLine"
                        color: root.cInkPrimary
                        font.family: root.captionFont(text)
                        font.pixelSize: root.pxCaption
                        font.weight: Font.Medium
                        running: plate.active && plate.switchPhase !== "out"
                        // Fit one complete pass inside the presenter's bounded
                        // reading lifetime, including pauses at both ends.
                        pixelsPerSecond: Math.max(42,overflow/Math.max(1,
                            Math.min(60,Math.max(4,2.5+String(plate.presented.text).length/4))-3.2))
                        resetKey: plate.presented.key
                    }
                    DispatchTicker {
                        objectName: "policeCaptionSourceTicker"
                        alignShortRight: root.radioMirrored
                        visible: plate.presented.showEnglish && text.length > 0
                        layoutSettled: !widthMorph.running && !heightMorph.running
                        width: parent.width
                        text: plate.singleLine(plate.presented.sourceText)
                        textObjectName: "policeCaptionSourceLine"
                        color: root.cSourceText
                        font.family: root.englishFont
                        font.pixelSize: root.pxSource
                        font.weight: Font.Medium
                        running: plate.active && plate.switchPhase !== "out" && visible
                        pixelsPerSecond: Math.max(42,overflow/Math.max(1,
                            Math.min(60,Math.max(4,2.5+String(plate.presented.text).length/4))-3.2))
                        resetKey: plate.presented.key
                    }
                }
            }
            Rectangle {
                objectName: "policeCaptionOutline"
                anchors.fill: parent
                radius: parent.radius
                color: "transparent"
                border.width: 1
                readonly property color strokeColor: root.cCaptionStroke
                border.color: strokeColor
                z: 5
            }

        }
    }
}
