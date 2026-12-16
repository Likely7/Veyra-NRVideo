// The application shell, rebuilt from the approved design.
//
// Structure comes from the prototype (index.html + app.css + board.js):
//   * a frameless window with the small 8px radius;
//   * a hidden top dock that drops in when the pointer reaches the top edge;
//   * one page visible at a time: home / min / pro / node / exp / set;
//   * in cinema mode the WINDOW ITSELF snaps to the film's aspect ratio so the
//     picture has no letterbox bars. The prototype's own technical note says the
//     window must resize to the film when a file opens (capture cards and games
//     are 16:9). The separate control window straddles its lower edge.
//
// The video is not in this scene graph. It stays the native D3D12 child window
// that apps/veyra-qml/main.cpp places over the item named "videoHost"; Qt hosts
// it and never composites it, which is what preserved present cost in S3.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "ExportLayout.js" as ExportLayout
import "Keyboard.js" as K

Window {
    id: root
    width: 1600
    height: 1000
    // 极简 follows the film, and a portrait film needs a narrow window (the dock is
    // about 330px wide).
    minimumWidth: cinema ? 360 : 720
    minimumHeight: 260
    visible: !test.portableUpdateProbe
    // The software scene graph cannot draw the Shape background. Keep the native
    // window opaque as well, including while its first frame is being produced.
    color: typeof vySoftwareUi !== "undefined" && vySoftwareUi ? (cinema ? Theme.videoBlack : Theme.bgOuter) : "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: "Veyra " + veyra.version

    // Page ids match the prototype's PAGES keys so a design screenshot and an
    // app screenshot can be compared under the same name.
    property string page: "home"
    readonly property bool onboardingActive: onboarding.visible
    readonly property int controllerInset: controllerPanel.rightInset
    readonly property int videoAreaWidth: Math.max(0, width - controllerInset)
    onControllerInsetChanged: Qt.callLater(videoHost.syncRect)
    readonly property real topChromeInset: (!root.fullscreen && (dock.pinned || perfPill.visible)) ? 48 : 0
    onTopChromeInsetChanged: Qt.callLater(videoHost.syncRect)
    // The node page splitter: height of its video card (picture + 40px bar).
    property real nodeVideoHeight: 330
    // Every navigation goes through here: "专业" means the node page while the
    // node configuration is active, so the dock never drops into the list UI.
    function goPageTarget(p) { return p === "pro" && veyra.nodeMode === 1 ? "node" : p }
    function goPage(p) { page = goPageTarget(p) }
    property string settingsSection: "look"
    property string pendingProTab: ""
    property int pendingProEffect: -1
    // 设置 → 赞助作者, from the home page's coffee line.
    function showSponsor() {
        root.settingsSection = "sponsor"
        if (settingsPage) settingsPage.section = "sponsor"
        goPage("set")
    }
    // Test switches from the command line (main.cpp, G0.3); empty in normal use.
    readonly property var test: typeof vyTest !== "undefined" ? vyTest : ({})
    readonly property real testAspect: test.aspect !== undefined ? test.aspect : 0
    readonly property bool cinema: page === "min"
    // Maximized behaves like fullscreen for geometry: the screen owns the size,
    // so the cinema aspect rule must not fight the window manager.
    readonly property bool maximized: visibility === Window.Maximized
    // Use visibility directly: leaving fullscreen clears fullTarget before the
    // Maximized binding settles. The cinema animation must not resize a screen
    // sized window during that transition.
    readonly property bool screenSized: fullTarget || fullRestorePending || visibility === Window.FullScreen || visibility === Window.Maximized
    function toggleMaximized() {
        if (fullRestorePending) return
        // The dock's restore button must also leave fullscreen, using the same
        // saved window state and cleanup as F11 / the transport button.
        if (fullscreen) { toggleFullscreen(); return }
        visibility = maximized ? Window.Windowed : Window.Maximized
        veyra.logUi("ui-window", "maximized=" + (visibility === Window.Maximized))
    }
    Binding { target: Theme; property: "reduced"; value: veyra.reducedMotion || root.test.reducedMotion === true }
    Binding { target: Theme; property: "accentName"; value: veyra.preferences.accent || "orange" }
    Binding { target: Theme; property: "paletteName"; value: veyra.preferences.palette || "classic" }
    Binding { target: Theme; property: "backdropLevel"; value: veyra.preferences.backdrop !== undefined ? veyra.preferences.backdrop : 1 }

    // Cinema geometry: the main window ends at the picture. The independent pill
    // can extend below it without leaving an opaque strip in this window.
    // 16:9 until a source reports its own shape: a PS5 / capture session has no
    // aspect while it connects, and 2.39 then left a thin black strip.
    property real filmAspect: 16 / 9
    readonly property real reportedAspect: veyra.previewAspect
    onReportedAspectChanged: if (reportedAspect < 0.2) fitToFilm(16 / 9)
    property string lastPage: "home"
    property real heightBeforeCinema: 0
    // The floating playback bar now sits inside the picture's bottom edge in 极简 mode,
    // matching fullscreen with zero overhang below the window.
    readonly property rect screenArea: veyra.screenAvailableAt(root.x + root.width / 2, root.y + 20)
    readonly property real maxPictureHeight: Math.max(200, root.screenArea.height - 16)
    readonly property real pictureHeight: Math.min(Math.round(width / filmAspect), maxPictureHeight)
    // The width a tall film took away, given back when a wider film fits again.
    property real widthBeforeNarrow: 0

    function fitToFilm(aspect) {
        if (aspect > 0.2 && aspect < 5.0) filmAspect = aspect
        // The page, not `cinema`: onPageChanged calls this before that binding updates.
        if (page !== "min" || screenSized) return
        // Narrow the window for a film too tall for the screen, keeping its centre.
        let w = widthBeforeNarrow > 0 ? widthBeforeNarrow : width
        if (Math.round(w / filmAspect) > maxPictureHeight)
            w = Math.max(minimumWidth, Math.round(maxPictureHeight * filmAspect))
        if (Math.abs(w - width) >= 1) {
            if (widthBeforeNarrow <= 0) widthBeforeNarrow = width
            x += Math.round((width - w) / 2)
            width = w
        }
        if (widthBeforeNarrow > 0 && w >= widthBeforeNarrow) widthBeforeNarrow = 0
        height = Math.round(pictureHeight)
        keepPillOnScreen()
    }
    function keepPillOnScreen() {
        const a = root.screenArea
        const bottom = a.y + a.height
        if (y + pictureHeight + 8 > bottom) y = Math.max(a.y, bottom - pictureHeight - 8)
    }
    // .vy.cine transition: height .7s var(--spring-soft)
    Behavior on height {
        enabled: root.cinema && !root.screenSized
        NumberAnimation { duration: Theme.d(700); easing.bezierCurve: Theme.springSoft }
    }
    onWidthChanged: {
        if (cinema && !screenSized) height = Math.round(pictureHeight)
        videoHost.syncRect()
    }
    // The window height animates towards the film's aspect, so the picture area has
    // to follow every step of that animation. Without this the host kept its
    // previous height and the picture sat inside black bars - exactly what cinema
    // mode exists to avoid.
    onHeightChanged: videoHost.syncRect()
    onMaximizedChanged: {
        if (visibility === Window.Windowed && cinema && !fullTarget && !fullRestorePending) height = Math.round(pictureHeight)
        videoHost.syncRect()
    }
    onPageChanged: {
        if (onboarding.visible) onboarding.close()
        if (page === "node" && veyra.nodeMode !== 1) {
            veyra.nodeMode = 1
            if (veyra.nodeMode !== 1) { page = "pro"; return }
        } else if (page === "pro" && veyra.nodeMode === 1) {
            veyra.nodeMode = 0
        }
        // Tell the bridge where the user is, so a command like "open a file" can
        // behave differently from home than from the professional page.
        if (veyra.currentPage !== page) veyra.currentPage = page
        // A page the user picks while the Home panel is up ends it there: closing
        // the panel later does not snap back to the page it was opened from.
        if (quickPanel && !instantPage) {
            quickReturnPage = ""
            if (page !== "pro" && page !== "node") quickPanel = false
        }
        // Test the page itself: the cinema binding may not have caught up with
        // this change yet, and a stale value shrank the page after min instead.
        // Leaving 极简 gives the window back the height it had before (core.js
        // clears the cinema height on any other page).
        const wasCinema = lastPage === "min"
        lastPage = page
        if (!screenSized && wasCinema && page !== "min" && widthBeforeNarrow > 0) {
            // A tall film narrowed the window; the other pages get their width back.
            x -= Math.round((widthBeforeNarrow - width) / 2)
            width = widthBeforeNarrow
            widthBeforeNarrow = 0
        }
        if (!screenSized && page !== "min" && width < 720) { x -= Math.round((720 - width) / 2); width = 720 }
        if (screenSized) { /* the screen is the window */ }
        else if (page === "min") { if (!wasCinema) heightBeforeCinema = height; fitToFilm(filmAspect) }
        else if (wasCinema && heightBeforeCinema >= 400) height = heightBeforeCinema
        else if (height < 600) height = 800
        if (page === "min") { cineControls = true; cineHide.restart() }
        // core.js app.go: the old page sinks (.22s) and the new one shows 150 ms
        // later with its [data-in] items rising. Reduced motion shows it at once.
        const prev = shownPage
        if (prev === page) return
        leavingPage = Theme.reduced || prev === "" || instantPage ? "" : prev
        if (prev === "home" || prev === "set") videoHost.syncRect()
        if (leavingPage !== "") { leaveAnim.restart(); showTimer.restart() }
        else showPage(false)
    }
    // The page on screen (entering or settled) and the one sinking out.
    property string shownPage: "home"
    readonly property var proPage: proLoader.item
    readonly property var nodePage: nodeLoader.item
    readonly property var exportPage: exportLoader.item
    readonly property var settingsPage: settingsLoader.item
    readonly property var pageItems: [homePage, minPage, proPage, nodePage, exportPage, settingsPage]
    property string leavingPage: ""
    function showPage(animated) {
        shownPage = page
        if (animated)
            // By list, not pages.children: hidden pages are out of the scene (VPage.home).
            for (const p of root.pageItems) if (p && p.pageId === page) p.enter()
        // The video rect follows the page, and it must be settled before the
        // engine opens anything: it samples the window's client size once. It moves
        // here, once, not at the click: the native window cannot fade with the pages.
        videoHost.syncRect()
    }
    Timer { id: showTimer; interval: 150; onTriggered: root.showPage(true) }
    // @keyframes sink { to { opacity: 0; transform: scale(.985) } }, .22s --out.
    property real leaveT: 0
    NumberAnimation {
        id: leaveAnim
        target: root; property: "leaveT"; from: 0; to: 1
        duration: 220; easing.bezierCurve: Theme.easeOut
        onFinished: root.leavingPage = ""
    }

    // Background: pure black in cinema mode (the picture is the window), the
    // three-stop gradient otherwise - the prototype's .vy / .vy.cine split.
    VBackdrop {
        id: backdrop
        anchors.fill: parent
        visible: !root.cinema
        strokeColor: root.cinema ? "transparent" : Theme.stroke
    }

    // Below the fullscreen quick-adjust panels. In normal windows the same
    // backdrop belongs to the page's video area, above the opaque card itself.
    Item {
        id: fullscreenBackgroundHost
        anchors.fill: parent
    }
    FullscreenBackground {
        id: ultrawideBackground
        readonly property Item previewHost: root.fullscreen ? null
            : root.shownPage === "pro" ? (root.proPage ? root.proPage.videoBackgroundHost : null)
            : root.shownPage === "node" ? (root.nodePage ? root.nodePage.videoBackgroundHost : null)
            : root.shownPage === "min" ? minPage.videoBackgroundHost : null
        parent: previewHost || fullscreenBackgroundHost
        width: videoHost.width
        height: videoHost.height
        active: root.shownPage === root.page && veyra.hasSource
            && (previewHost !== null || (root.fullscreen && root.page !== "home" && root.page !== "set"))
            && (veyra.aspectMode === 0 || veyra.aspectMode >= 4)
        pictureAspect: root.reportedAspect
        pixelRatio: root.Screen.devicePixelRatio
        settingsOpen: root.page === "set" && root.settingsSection === "look"
    }

    // The one host item for the native video window; main.cpp finds it by name.
    // Exactly one must exist in the tree: an earlier version had a copy in each
    // page and the engine bound its swapchain to a hidden, zero-sized one.
    Item {
        id: videoHost
        objectName: "videoHost"
        visible: false          // geometry proxy; the native window draws pixels
        function syncRect() {
            const r = root.videoRect()
            x = r.x; y = r.y; width = r.width; height = r.height
        }
    }

    readonly property var gameSubHudState: ({
        active: veyra.gameSubEnabled,
        caption: veyra.gameSubCaption,
        music: veyra.gameSubMusic,
        policeStatus: veyra.gameSubPolice.status || null,
        policeEnabled: Number(veyra.preferences.gameSubPoliceEnabled ?? 1) !== 0,
        policeDisplayMode: Number(veyra.preferences.gameSubPoliceDisplayMode ?? 1),
        policePosition: Number(veyra.preferences.gameSubPolicePosition ?? 0) === 1 ? "bottomRight" : "topLeft",
        timeSeconds: veyra.gameSubPolice.timeSeconds || 0,
        radioEnabled: Number(veyra.preferences.gameSubRadioEnabled ?? 1) !== 0,
        npcEnabled: Number(veyra.preferences.gameSubNpcEnabled ?? 1) !== 0,
        musicSize: Number(veyra.preferences.gameSubLyricsSize ?? 1),
        musicEnabled: Number(veyra.preferences.gameSubLyricsEnabled ?? 1) !== 0,
        musicPosition: ["right","left","top","bottom"][Number(veyra.preferences.gameSubLyricsPosition ?? 0)] || "right",
        displayMode: veyra.gameSubDisplayMode,
        size: Number(veyra.preferences.gameSubSize ?? 1),
        position: ["belowOfficial","top","aboveOfficial"][Number(veyra.preferences.gameSubPosition ?? 0)],
        reducedMotion: veyra.reducedMotion
    })
    readonly property bool gameSubDisplayActive: root.visible && root.visibility !== Window.Minimized
        && root.shownPage === root.page && veyra.hasSource === true
        && ["min","pro","node"].indexOf(root.page) >= 0
        && !root.onboardingActive && veyra.gameSubEnabled === true
    readonly property bool recordOverlaysEnabled: veyra.preferences?.recordGameSubHud !== false
    readonly property bool virtualCamOverlaysEnabled: veyra.preferences?.virtualCameraSubtitles !== false
    readonly property bool gameSubCaptureActive: veyra.gameSubEnabled === true
        && (veyra.recordingState?.includeGameSubHud === true
            || (veyra.recordingState?.active === true && recordOverlaysEnabled)
            || (veyra.replayEnabled === true && recordOverlaysEnabled)
            || (veyra.virtualCameraEnabled === true && virtualCamOverlaysEnabled))

    // In-swapchain GPU HUD state controller (zero external HWND, zero duplicate QML engine).
    QtObject {
        id: videoOverlayController
        objectName: "videoOverlayController"
        property bool ready: false
        property bool displaySyncQueued: false
        property bool captureSyncQueued: false
        property bool lastDisplayActive: false
        property bool lastCaptureActive: false
        property string lastLayoutKey: ""
        property int layoutRevision: 0
        property var layoutData: ({videoRect:Qt.rect(0,0,0,0),captionRect:Qt.rect(0,0,0,0),fontPx:0})
        readonly property real pixelRatio: root.Screen.devicePixelRatio || 1
        readonly property real viewportWidth: Math.max(1, videoHost.width)
        readonly property real viewportHeight: Math.max(1, videoHost.height)
        readonly property int bottomInset: Number(veyra.subtitleBottomInset || 0)
        readonly property var gameSubDisplayState: buildDisplayState(root.gameSubDisplayActive)

        function buildDisplayState(active) {
            return Object.assign({}, root.gameSubHudState, {
                active: active,
                layout: layoutData,
                bottomInset: bottomInset,
                pixelRatio: pixelRatio,
                viewportWidth: viewportWidth,
                viewportHeight: viewportHeight
            })
        }
        function layoutCacheKey() {
            const outSummary = String(veyra.outputSummary || "")
            const outDims = String(veyra.outputWidth || 0) + "x" + String(veyra.outputHeight || 0)
            const srcDims = String(veyra.sourceWidth || 0) + "x" + String(veyra.sourceHeight || 0)
            return viewportWidth + "|" + viewportHeight + "|" + pixelRatio + "|" + outSummary
                + "|" + outDims + "|" + srcDims + "|" + bottomInset + "|" + layoutRevision
        }
        function updateLayout() {
            if (!root.gameSubDisplayActive) return false
            const key = layoutCacheKey()
            if (key === lastLayoutKey) return false
            lastLayoutKey = key
            layoutData = veyra.videoOverlayLayout(viewportWidth, viewportHeight, pixelRatio)
            return true
        }
        function scheduleDisplaySync() {
            if (!ready || displaySyncQueued) return
            if (!root.gameSubDisplayActive && !lastDisplayActive) return
            displaySyncQueued = true
            Qt.callLater(flushDisplayHud)
        }
        function flushDisplayHud() {
            displaySyncQueued = false
            if (!root.gameSubDisplayActive) {
                if (lastDisplayActive) {
                    lastDisplayActive = false
                    if (typeof veyra.updateDisplayHud === "function")
                        veyra.updateDisplayHud(buildDisplayState(false))
                }
                return
            }
            updateLayout()
            lastDisplayActive = true
            if (typeof veyra.updateDisplayHud === "function")
                veyra.updateDisplayHud(buildDisplayState(true))
        }
        function scheduleCaptureSync() {
            if (!ready || captureSyncQueued) return
            if (!root.gameSubCaptureActive && !lastCaptureActive) return
            captureSyncQueued = true
            Qt.callLater(flushCaptureHud)
        }
        function flushCaptureHud() {
            captureSyncQueued = false
            if (root.gameSubCaptureActive) {
                lastCaptureActive = true
                if (typeof veyra.updateCaptureHud === "function")
                    veyra.updateCaptureHud(root.gameSubHudState)
                else if (typeof veyra.updateRecordingHud === "function")
                    veyra.updateRecordingHud(root.gameSubHudState)
            } else if (lastCaptureActive) {
                lastCaptureActive = false
                const inactive = ({ active: false })
                if (typeof veyra.updateCaptureHud === "function")
                    veyra.updateCaptureHud(inactive)
                else if (typeof veyra.updateRecordingHud === "function")
                    veyra.updateRecordingHud(inactive)
            }
        }

        onPixelRatioChanged: scheduleDisplaySync()
        onViewportWidthChanged: scheduleDisplaySync()
        onViewportHeightChanged: scheduleDisplaySync()
        onBottomInsetChanged: scheduleDisplaySync()

        property Connections rootConnections: Connections {
            target: root
            function onGameSubDisplayActiveChanged() { videoOverlayController.scheduleDisplaySync() }
            function onGameSubCaptureActiveChanged() { videoOverlayController.scheduleCaptureSync() }
            function onGameSubHudStateChanged() {
                videoOverlayController.scheduleDisplaySync()
                videoOverlayController.scheduleCaptureSync()
            }
            function onScreenChanged() { videoOverlayController.scheduleDisplaySync() }
        }
        property Connections bridgeConnections: Connections {
            target: veyra
            function onSnapshotChanged() {
                if (root.gameSubDisplayActive && videoOverlayController.layoutCacheKey() !== videoOverlayController.lastLayoutKey)
                    videoOverlayController.scheduleDisplaySync()
            }
            function onPreferencesChanged() {
                videoOverlayController.layoutRevision += 1
                videoOverlayController.scheduleDisplaySync()
            }
            function onSubtitlesChanged() {
                videoOverlayController.layoutRevision += 1
                videoOverlayController.scheduleDisplaySync()
            }
            function onCompareChanged() {
                videoOverlayController.layoutRevision += 1
                videoOverlayController.scheduleDisplaySync()
            }
            function onGameSubHudLoadFailed(message) {
                veyra.gameSubEnabled = false
                veyra.logUi("gamesub-hud", message)
                toast.show(message, false)
            }
        }
        Component.onCompleted: {
            ready = true
            scheduleDisplaySync()
            scheduleCaptureSync()
        }
    }

    // Where the picture sits, per page, computed from the design's own layout
    // numbers rather than read from a laid-out child. A child reports 0x0 on the
    // frame the user opens a file, and that once produced a 1x1 swapchain.
    function videoRect() {
        // Fullscreen is a video-only viewport (AppShell): the picture is the screen
        // and the controls float above it in their own window (FullscreenBar).
        if ((fullscreen || (maximized && page === "min")) && page !== "home" && page !== "set")
            return { x: 0, y: 0, width: videoAreaWidth, height: height }
        switch (page) {
        case "min":
            // .min .stage: full width, height = the picture height.
            return { x: 0, y: 0, width: videoAreaWidth, height: Math.round(pictureHeight) }
        case "pro":
            // Share the page's responsive header, transport and status dimensions.
            // A second fixed-height formula let the HWND cover the playback bar.
            return root.proPage ? root.proPage.videoViewport : { x: 0, y: 0, width: 0, height: 0 }
        case "node":
            return root.nodePage ? root.nodePage.videoViewport : { x: 0, y: 0, width: 0, height: 0 }
        case "exp":
            return ExportLayout.calculate(videoAreaWidth, height, root.exportPage ? root.exportPage.compactTab : false, root.topChromeInset).video
        default:
            return { x: 0, y: 0, width: 0, height: 0 }
        }
    }

    // Pages live for the whole session so switching never loses a half-edited
    // chain; only the visible page owns the video window.
    Item {
        id: pages
        anchors.fill: parent
        anchors.rightMargin: root.controllerInset
        // In fullscreen the picture covers the page, and the native video window
        // passes the pointer through: a hidden page control must not take a click
        // meant for the picture.
        visible: !root.fullscreen || root.page === "home" || root.page === "set" || root.quickPanelShown
        // Each page is shown while current or while sinking out; the sinking one
        // takes no input (.page.leave { pointer-events: none }).
        HomePage {
            id: homePage
            pageId: "home"
            home: pages
            onRequestPage: p => root.goPage(p)
            onRequestSponsor: root.showSponsor()
            onRequestGuide: dialogs.openCaptureGuide()
            onRequestOnboarding: if (root.page === "home" && dialogs.dialog === "") onboarding.start()
        }
        MinimalPage {
            id: minPage
            pageId: "min"
            dragStripHeight: 0
            home: pages
            onRequestPage: p => root.goPage(p)
            onRequestAspect: aspect => { if (root.testAspect <= 0) root.fitToFilm(aspect) }
            onRequestFullscreen: root.toggleFullscreen()
        }
        // Heavy pages (Pro/Node/Export/Settings) are lazy-loaded on demand so startup
        // to Home or Minimal does not instantiate ~6,600 lines of hidden QML.
        Loader {
            id: proLoader
            property bool keepLoaded: false
            active: keepLoaded || root.page === "pro" || root.shownPage === "pro" || root.leavingPage === "pro"
                    || root.onboardingActive || root.test.tab !== undefined || root.test.menu !== undefined
                    || root.test.motionProbe === "page" || root.test.motionProbe === "menu"
            onLoaded: {
                Qt.callLater(() => { proLoader.keepLoaded = true })
                if (root.pendingProEffect >= 0) { item.selectedEffect = root.pendingProEffect; root.pendingProEffect = -1 }
                if (root.pendingProTab.length > 0) { item.tab = root.pendingProTab; root.pendingProTab = "" }
                if (root.page === "pro" && !root.fullscreen) Qt.callLater(videoHost.syncRect)
            }
            sourceComponent: ProPage {
                pageId: "pro"
                topChromeInset: root.topChromeInset
                onVideoViewportChanged: if (root.page === "pro" && !root.fullscreen) videoHost.syncRect()
                home: pages
                onboardingActive: root.onboardingActive
                playlistActionEnabled: root.playlistActionEnabled
                controllerPanelAvailable: root.controllerEntryAvailable
                controllerPanelOpen: controllerPanel.opened
                overlay: root.quickPanelShown && root.page === "pro"
                onRequestFullscreen: root.toggleFullscreen()
                onRequestPage: p => root.goPage(p)
                onRequestDialog: key => dialogs.open(key)
                onRequestGuide: dialogs.openCaptureGuide()
                onRequestDiagnostics: perfDialog.open()
                onRequestControllerPanel: root.toggleControllerPanel()
                onRequestNrTuning: (idx, tab) => nrTuningWindow.openLayer(idx, tab)
                onRequestSettingsSection: sec => {
                    root.settingsSection = sec
                    if (root.settingsPage) root.settingsPage.section = sec
                    root.goPage("set")
                }
            }
        }
        Loader {
            id: nodeLoader
            property bool keepLoaded: false
            active: keepLoaded || root.page === "node" || root.shownPage === "node" || root.leavingPage === "node"
            onLoaded: {
                Qt.callLater(() => { nodeLoader.keepLoaded = true })
                if (root.page === "node" && !root.fullscreen) Qt.callLater(videoHost.syncRect)
            }
            sourceComponent: NodePage {
                pageId: "node"
                topChromeInset: root.topChromeInset
                dragStripHeight: 14 + root.topChromeInset
                onVideoViewportChanged: if (root.page === "node" && !root.fullscreen) videoHost.syncRect()
                home: pages
                videoHeight: root.nodeVideoHeight
                overlay: root.quickPanelShown && root.page === "node"
                onVideoHeightEdited: h => { root.nodeVideoHeight = h; videoHost.syncRect() }
                onRequestFullscreen: root.toggleFullscreen()
                onRequestPage: p => root.goPage(p)
                onRequestDialog: key => dialogs.open(key)
                onRequestNrTuning: (idx, tab) => nrTuningWindow.openLayer(idx, tab)
                onRequestInspector: (index, type) => {
                    root.pendingProEffect = index
                    root.pendingProTab = type === "color" ? "color" : "quality"
                    if (root.proPage) {
                        root.proPage.selectedEffect = index
                        root.proPage.tab = root.pendingProTab
                        root.pendingProEffect = -1
                        root.pendingProTab = ""
                    }
                    veyra.selectedNrLayer = index
                    veyra.selectedColourLayer = index
                    root.page = "pro"
                }
            }
        }
        Loader {
            id: exportLoader
            active: root.page === "exp" || root.shownPage === "exp" || root.leavingPage === "exp"
            onLoaded: if (root.page === "exp" && !root.fullscreen) Qt.callLater(videoHost.syncRect)
            sourceComponent: ExportPage { pageId: "exp"; home: pages; topChromeInset: root.topChromeInset; onRequestPage: p => root.goPage(p) }
        }
        Loader {
            id: settingsLoader
            active: root.page === "set" || root.shownPage === "set" || root.leavingPage === "set"
            onLoaded: {
                if (root.settingsSection.length > 0) item.section = root.settingsSection
            }
            sourceComponent: SettingsPage {
                pageId: "set"
                home: pages
                topChromeInset: root.topChromeInset
                fullscreenBackground: ultrawideBackground
                fullscreenDisplays: root.fullscreenDisplays
                onSectionChanged: root.settingsSection = section
                onRequestPage: p => {
                    if (p === "perf-diagnostics") perfDialog.open()
                    else if (p === "translation" || p === "update" || p === "xbox") dialogs.open(p)
                    else root.goPage(p)
                }
            }
        }
    }

    // The five dialogs sit above the pages and below the dock's own tooltips.
    DialogHost {
        id: dialogs
        anchors.fill: parent
        anchors.rightMargin: root.controllerInset
        controllerPanel: controllerPanel
        onboardingActive: root.onboardingActive
        // The dialogs open the source through the bridge; show the picture.
        onStartPs5: if (root.page === "home") root.goPage("min")
        onStartMoonlight: if (root.page === "home") root.goPage("min")
        onStartXbox: {
            if (root.page === "set") root.goPage("pro")
            else if (root.page === "home") root.goPage("min")
        }
        onStartScreen: if (root.page === "home") root.goPage("min")
        onStartScreenCrop: {
            root.goPage("min")
            screenCrop.begin(veyra.screenOptions)
        }
    }

    OnboardingGuide {
        id: onboarding
        parent: root.contentItem
        z: 1100
        property var savedProView
        property real savedCaptureScroll
        property real savedHomeScroll
        targetFor: key => {
            if (key === "capture") return { item: homePage.captureCard(), viewport: homePage.sourceViewport }
            if (dialogs.dialog === "capture") return dialogs.captureSettings ? dialogs.captureSettings.onboardingTarget(key) : null
            return root.proPage ? root.proPage.onboardingTarget(key) : null
        }
        onAboutToShow: {
            proLoader.keepLoaded = true
            dialogs.ensureCaptureLoaded()
            savedProView = root.proPage ? root.proPage.saveOnboardingView() : null
            savedCaptureScroll = dialogs.captureSettings ? dialogs.captureSettings.bodyViewport.contentY : 0
            savedHomeScroll = homePage.sourceViewport.contentY
        }
        onStepRequested: step => {
            // Only the displayed page changes. The player, remembered page and
            // native video window stay in the same state as on the home page.
            if (step.tab) {
                proLoader.keepLoaded = true
                dialogs.close()
                if (root.proPage) root.proPage.showOnboardingStep(step)
                root.shownPage = "pro"
            } else {
                root.shownPage = "home"
                dialogs.dialog = step.target === "capture" ? "" : "capture"
            }
        }
        onAboutToHide: {
            dialogs.close()
            if (dialogs.captureSettings) dialogs.captureSettings.bodyViewport.contentY = savedCaptureScroll
            homePage.sourceViewport.contentY = savedHomeScroll
            root.shownPage = "home"
            if (root.proPage && savedProView) root.proPage.restoreOnboardingView(savedProView)
        }
        onClosed: if (root.page === "home" && dialogs.dialog === "") homePage.onboardingEntry.forceActiveFocus()
    }

    // The dock floats above every page and retracts on its own.
    TopDock {
        id: dock
        width: root.videoAreaWidth
        controllerPanelAvailable: root.controllerEntryAvailable
        controllerPanelOpen: controllerPanel.opened
        onRequestControllerPanel: root.toggleControllerPanel()
        // The node page is the professional mode's node view.
        currentPage: root.page === "node" ? "pro" : root.page
        maximized: root.maximized || root.fullscreen
        pinned: root.test.dockPinned === true || veyra.preferences.dockPinned === true
        locked: root.fullLocked
        forcedTip: root.test.tip !== undefined ? root.test.tip : ""
        opened: pinned
        // In fullscreen only the picture is on screen, so another page (专业 above all)
        // would change nothing visible: leave fullscreen first, as the pill's menu does.
        onRequestPage: p => {
            if (root.fullscreen && root.goPageTarget(p) !== root.page) root.toggleFullscreen()
            root.goPage(p)
        }
        onRequestMinimize: root.showMinimized()
        onRequestMaximize: root.toggleMaximized()
        onRequestClose: root.close()
        onRequestMove: if (!root.fullscreen) root.startSystemMove()
        pillToggleVisible: veyra.hasSource && (root.page === "min" || root.fullscreen)
        pillHidden: root.pillHidden
        onRequestTogglePill: root.setPillHidden(!root.pillHidden)
    }

    // Frameless window: the system resizes from 6px borders and 12px corners.
    Repeater {
        model: [
            { e: Qt.LeftEdge, c: Qt.SizeHorCursor }, { e: Qt.RightEdge, c: Qt.SizeHorCursor },
            { e: Qt.TopEdge, c: Qt.SizeVerCursor }, { e: Qt.BottomEdge, c: Qt.SizeVerCursor },
            { e: Qt.LeftEdge | Qt.TopEdge, c: Qt.SizeFDiagCursor }, { e: Qt.RightEdge | Qt.BottomEdge, c: Qt.SizeFDiagCursor },
            { e: Qt.RightEdge | Qt.TopEdge, c: Qt.SizeBDiagCursor }, { e: Qt.LeftEdge | Qt.BottomEdge, c: Qt.SizeBDiagCursor }
        ]
        delegate: MouseArea {
            required property var modelData
            readonly property bool l: (modelData.e & Qt.LeftEdge) !== 0
            readonly property bool r: (modelData.e & Qt.RightEdge) !== 0
            readonly property bool t: (modelData.e & Qt.TopEdge) !== 0
            readonly property bool b: (modelData.e & Qt.BottomEdge) !== 0
            readonly property bool corner: (l || r) && (t || b)
            objectName: "window-resize-" + modelData.e
            // Above the dialog layer (z 100): an open dialog must not stop the
            // window from being resized.
            z: 130
            enabled: !root.fullscreen && !root.maximized
            visible: enabled
            width: corner ? 12 : (l || r) ? 6 : root.width - 24
            height: corner ? 12 : (t || b) ? 6 : root.height - 24
            x: l ? 0 : r ? root.width - width : 12
            y: t ? 0 : b ? root.height - height : 12
            cursorShape: modelData.c
            onPressed: root.startSystemResize(modelData.e)
        }
    }

    // Drag and drop opens the file (AppShell WM_DROPFILES).
    DropArea {
        anchors.fill: parent
        onDropped: drop => {
            if (!drop.hasUrls || drop.urls.length === 0) return
            drop.accept(Qt.CopyAction)
            veyra.openDroppedUrls(drop.urls)
        }
    }

    // Keyboard, aligned with AppShell's message loop. Text fields keep their own
    // keys (Qt's shortcut override), so typing in a field never seeks. V (hold for
    // the original picture) needs its release as well; main.cpp handles it.
    readonly property bool fullscreen: visibility === Window.FullScreen
    // Set before the visibility changes: Windows resizes the window first, and the
    // cinema rule would otherwise snap that fullscreen size back to the film.
    property bool fullTarget: false
    property int fullRestoreVisibility: Window.Windowed
    // Keep cinema sizing suspended while Windows restores or moves a window.
    property bool fullRestorePending: false
    property var fullscreenPlacement: null
    readonly property var fullscreenDisplays: Qt.application.screens.length > 0 ? veyra.fullscreenDisplays() : []

    onFullscreenDisplaysChanged: Qt.callLater(checkFullscreenDisplay)
    function checkFullscreenDisplay() {
        const placement = fullscreenPlacement
        if (placement && !fullscreenDisplays.some(display => display.id === placement.target)) {
            restoreFullscreenWindow(true)
            toast.show(qsTr("全屏显示器已断开，已恢复窗口。"), true)
        }
    }
    property bool fullLocked: false
    // Fullscreen quick-adjust panel (Home): the professional mode's own controls
    // over the picture - the list inspector (with the performance orbs) in list
    // mode, the node canvas along the bottom in node mode (veyra.nodeMode). From
    // 极简 the professional page becomes current underneath the fullscreen picture
    // while the panel is open, and 极简 returns when it closes.
    property bool quickPanel: false
    property string quickReturnPage: ""
    // A page change the user cannot see (under the fullscreen picture) skips the
    // sink animation, so the old page never flashes over the picture.
    property bool instantPage: false
    readonly property bool quickPanelShown: fullscreen && quickPanel && (page === "pro" || page === "node") && !fullLocked
    function switchPageInstantly(p) { instantPage = true; page = p; instantPage = false }
    function toggleQuickPanel() {
        if (quickPanel) { closeQuickPanel(); return }
        const target = veyra.nodeMode === 1 ? "node" : "pro"
        if (page !== target) {
            if (page !== "pro" && page !== "node") quickReturnPage = page
            switchPageInstantly(target)
        }
        quickPanel = true
    }
    function closeQuickPanel() {
        quickPanel = false
        if (quickReturnPage !== "") { const p = quickReturnPage; quickReturnPage = ""; switchPageInstantly(p) }
    }
    onQuickPanelShownChanged: veyra.logUi("ui-fullscreen", "quick panel shown=" + quickPanelShown)
    FullscreenTimingPanel {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 16
        width: Math.min(330, Math.max(180, parent.width - 424))
        maximumHeight: Math.max(120, root.height - (root.page === "node" ? Math.min(root.height * 0.6, 460) : 90))
        visible: root.quickPanelShown && veyra.hasSource
        onCloseRequested: root.closeQuickPanel()
        z: 75
    }
    onFullscreenChanged: {
        veyra.setPresentationFullscreen(fullscreen)
        fullTarget = fullscreen
        if (!fullscreen) {
            fullLocked = false
            closeQuickPanel()
            if (cinema && visibility === Window.Windowed && !fullRestorePending) height = Math.round(pictureHeight)
        }
        fullControls = true
        fullHide.restart()
        videoHost.syncRect()
    }
    function restoreFullscreenWindow(disconnected) {
        const previous = fullscreenPlacement
        const reposition = previous !== null && (previous.moved || disconnected)
        fullscreenPlacement = null
        fullRestorePending = reposition || fullRestoreVisibility === Window.Maximized
        fullTarget = false
        visibility = reposition ? Window.Windowed : fullRestoreVisibility
        Qt.callLater(function() {
            if (reposition) {
                veyra.placeFullscreenWindow(root, previous.origin, previous.rect)
                root.visibility = root.fullRestoreVisibility
                videoHost.syncRect()
            }
            root.fullRestorePending = false
        })
        veyra.logUi("ui-fullscreen", "enabled=" + fullscreen)
    }
    function enterFullscreenOnDisplay(origin, target) {
        fullscreenPlacement = null
        let moved = false
        if (target) {
            const rect = Qt.rect(x, y, width, height)
            moved = origin !== target && veyra.placeFullscreenWindow(root, target, Qt.rect(0, 0, 0, 0))
            if (origin === target || moved)
                fullscreenPlacement = {origin: origin, target: target, rect: rect, moved: moved}
        }
        visibility = Window.FullScreen
        fullRestorePending = false
        if (moved) Qt.callLater(videoHost.syncRect)
        veyra.logUi("ui-fullscreen", "enabled=" + fullscreen)
    }
    function toggleFullscreen() {
        if (fullRestorePending) return
        if (!fullscreen && veyra.fullscreenMemorySafe === false) {
            toast.show(qsTr("本次播放检测到全屏显存持续增长，请使用窗口播放；重新打开片源后可再次测试全屏。"), true)
            veyra.logUi("ui-fullscreen", "blocked after sustained video-memory growth")
            return
        }
        fullLocked = false
        if (fullscreen) {
            restoreFullscreenWindow(false)
            return
        }
        fullRestoreVisibility = maximized ? Window.Maximized : Window.Windowed
        fullTarget = true
        const preference = veyra.preferences.fullscreenDisplay || ""
        const target = fullscreenDisplays.some(display => display.id === preference) ? preference : ""
        const origin = target ? veyra.fullscreenDisplayId(root) : ""
        if (target && origin !== target && maximized) {
            // Let Windows restore the normal rectangle before saving it and
            // moving across potentially different display scaling factors.
            fullRestorePending = true
            visibility = Window.Windowed
            Qt.callLater(function() { root.enterFullscreenOnDisplay(origin, target) })
        } else {
            enterFullscreenOnDisplay(origin, target)
        }
    }

    // G2.5 fullscreen controls. AppShell: any pointer movement shows the transport,
    // and 1.6 s without movement hides it (and the cursor) unless the pointer rests
    // on the bar or a menu is open; Ctrl+L locks it away. The bar is its own
    // top-level window (FullscreenBar.qml), because the native video window draws
    // above everything in this one.
    property bool fullControls: true
    property bool cineControls: true
    // Also consumed by the native video HWND: a QML cursor alone cannot hide
    // the class cursor of the foreign child window under a stationary pointer.
    readonly property bool fullscreenCursorHidden: fullscreen && (!fullControls || fullLocked)
        && !quickPanelShown && dialogs.dialog === ""
    function pointerActivity() {
        if (fullscreen) {
            if (fullLocked || root.test.fullBar === "hidden") return
            if (root.test.fullDebug === true) veyra.logUi("ui-fullscreen-debug", "pointer activity")
            if (!fullControls) { fullControls = true; veyra.logUi("ui-fullscreen", "controls shown by pointer") }
            fullHide.restart()
            return
        }
        if (cinema && root.test.fullBar !== "hidden") {
            cineLeaveHide.stop()
            if (!cineControls) cineControls = true
            cineHide.restart()
        }
    }
    Timer {
        id: fullHide
        interval: 1600
        onTriggered: {
            if (!root.fullscreen || !root.fullControls) return
            if (fullBar.hovered || fullBar.menuOpen || fullBar.interacting || root.test.fullBar === "shown") { restart(); return }
            root.fullControls = false
            veyra.logUi("ui-fullscreen", "controls hidden; video and subtitles only")
        }
    }
    Timer {
        id: cineHide
        interval: 2000
        onTriggered: {
            if (!root.cinema || root.fullscreen || !root.cineControls) return
            if (fullBar.hovered || fullBar.menuOpen || fullBar.interacting || root.test.fullBar === "shown") { restart(); return }
            root.cineControls = false
        }
    }
    Timer {
        id: cineLeaveHide
        interval: 260
        onTriggered: {
            if (!root.cinema || root.fullscreen) return
            if (pointerWatch.hovered || fullBar.hovered || fullBar.menuOpen || fullBar.interacting || root.test.fullBar === "shown") return
            root.cineControls = false
        }
    }
    // Every pointer move over this window (a HoverHandler sees them all, whatever
    // item is under the pointer; the video window passes them through). The cursor
    // hides with the controls, as in AppShell.
    HoverHandler {
        id: pointerWatch
        cursorShape: root.fullscreenCursorHidden ? Qt.BlankCursor : Qt.ArrowCursor
        // Qt re-sends hover while anything animates under a still pointer; only a
        // real change of position counts as movement.
        property point last: Qt.point(-1, -1)
        onHoveredChanged: {
            if (hovered) {
                cineLeaveHide.stop()
                root.pointerActivity()
            } else if (root.cinema && !root.fullscreen) {
                cineLeaveHide.restart()
            }
        }
        onPointChanged: {
            const p = point.scenePosition
            if (Math.abs(p.x - last.x) < 1 && Math.abs(p.y - last.y) < 1) return
            last = p
            root.pointerActivity()
            // Fullscreen: the top edge brings the dock down (极简 / 专业 switch in
            // place). Its own 12px hot zone sits under the native picture, where
            // hover is not always delivered, so the window-wide handler helps it.
            if (root.fullscreen && !root.fullLocked) {
                if (p.y <= 14) dock.open()
                else if (p.y > 90 && dock.opened && !dock.pinned) dock.opened = false
            }
        }
    }
    // Shared mask input follows the exact native host across list/node/cinema/fullscreen.
    ScreenCropEditor {
        id: screenCrop
        z: 94
        hostRect: Qt.rect(videoHost.x, videoHost.y, videoHost.width, videoHost.height)
        onCancelled: {
            veyra.stopPlayback()
            dialogs.open("screen-viewing")
        }
    }
    Connections {
        target: veyra
        function onMediaOpenRequested() { screenCrop.editing = false }
    }
    MouseArea {
        id: maskInput
        objectName: "mask-edit-input"
        x: videoHost.x; y: videoHost.y; width: videoHost.width; height: videoHost.height
        z: 80
        visible: veyra.hasSource && videoHost.width > 0 && videoHost.height > 0
                 && (veyra.protectionDrawShape.length > 0 || veyra.exclusionOverlayVisible)
        enabled: visible && !screenCrop.editing && dialogs.dialog === ""
        preventStealing: true
        cursorShape: veyra.protectionDrawShape.length > 0 ? Qt.CrossCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        property point start
        property bool drawing: false
        property bool moving: false
        onPressed: mouse => {
            const p = mapToItem(null, mouse.x, mouse.y)
            if (root.overVideoCover(p) || (root.quickPanelShown && ((root.proPage && root.proPage.overlayContains(p.x,p.y)) || (root.nodePage && root.nodePage.overlayContains(p.x,p.y))))) { mouse.accepted = false; return }
            start = Qt.point(mouse.x / width, mouse.y / height)
            drawing = veyra.protectionDrawShape.length > 0
            moving = !drawing && veyra.beginExclusionMove(start.x,start.y)
            if (!drawing && !moving) mouse.accepted = false
        }
        onPositionChanged: mouse => {
            if (!pressed) return
            if (drawing) veyra.updateProtectionDraw(start.x,start.y,mouse.x/width,mouse.y/height)
            else if (moving) veyra.updateExclusionMove(mouse.x/width,mouse.y/height)
        }
        onReleased: mouse => {
            if (drawing) veyra.commitProtectionDraw(start.x,start.y,mouse.x/width,mouse.y/height)
            else if (moving) { veyra.updateExclusionMove(mouse.x/width,mouse.y/height); veyra.endExclusionMove(true) }
            drawing = false; moving = false
        }
        onCanceled: { veyra.endExclusionMove(false); if (drawing) veyra.beginProtectionDraw(""); drawing=false; moving=false }
        Shortcut {
            sequence: "Escape"
            enabled: maskInput.moving
            onActivated: { veyra.endExclusionMove(false); maskInput.moving=false }
        }
    }
    // AppShell VideoSurface: a double click on the picture toggles fullscreen
    // (1.4.4 did both directions), unless locked. Windowed, only a double click
    // inside the picture counts; with the quick panel up, not one on the panel.
    // A click on the picture of a playing file pauses or resumes it (field request
    // 2026-10-02), and takes the keyboard back from a slider so the arrows seek again.
    // Live sources ignore it: a click to focus the window mid-game must not stop the
    // capture. The second click of a double click undoes the first; the double click
    // itself toggles fullscreen below.
    function pictureContains(p) {
        return p.x >= videoHost.x && p.y >= videoHost.y && p.x <= videoHost.x + videoHost.width
            && p.y <= videoHost.y + videoHost.height
    }
    // Anything floating over the picture is cut out of the video window (videoCover:
    // the dock, popovers, tips). A click on it belongs to it, never to the picture:
    // the window-wide handlers below used to see the dock's 专业模式 click too, so
    // leaving 极简 also paused or resumed the film (field report 2026-10-05).
    function overVideoCover(scenePoint) {
        const visit = item => {
            if (!item || !item.visible || item.opacity <= 0) return false
            if (!item.passiveVideoCover && (item.objectName === "videoCover" || item.videoCover === true)) {
                const q = item.mapFromItem(null, scenePoint.x, scenePoint.y)
                if (q.x >= 0 && q.y >= 0 && q.x <= item.width && q.y <= item.height) return true
            }
            for (let i = 0; i < item.children.length; ++i) if (visit(item.children[i])) return true
            return false
        }
        return visit(root.contentItem.parent ? root.contentItem.parent : root.contentItem)
    }
    // Windowed drag anywhere on the video canvas moves the window (Issue #116),
    // strictly scoped to videoHost so top header blank space keeps native VPage dragging.
    Item {
        id: pictureMoveZone
        x: videoHost.x
        y: videoHost.y
        width: videoHost.width
        height: videoHost.height
        visible: width > 0 && height > 0
        DragHandler {
            id: pictureMoveDrag
            objectName: "picture-move-drag"
            target: null
            enabled: !root.fullscreen && !root.maximized && !root.fullLocked && !screenCrop.editing
                     && dialogs.dialog === "" && !root.ps5InputLocked && !veyra.moonlightCaptured
                     && (root.page === "min" || root.page === "pro" || root.page === "node")
                     && veyra.protectionDrawShape.length === 0 && !veyra.exclusionOverlayVisible
                     && veyra.compareMode !== 2 && Math.abs((veyra.viewZoom || 1.0) - 1.0) < 0.005
            acceptedButtons: Qt.LeftButton
            dragThreshold: 6
            grabPermissions: PointerHandler.TakeOverForbidden
            onActiveChanged: {
                if (!active || root.fullscreen || root.maximized) return
                const pressPt = pictureMoveZone.mapToItem(null, centroid.pressPosition.x, centroid.pressPosition.y)
                if (root.overVideoCover(pressPt) || !root.pictureContains(pressPt)) return
                pictureTap.pressOnPicture = false
                root.startSystemMove()
            }
        }
    }
    TapHandler {
        id: pictureTap
        // Scaled game input deliberately catches mouse events instead of
        // forwarding wrong coordinates; they must not control the player either.
        enabled: !root.fullLocked && !screenCrop.editing
        // Judged where the press landed: by the release the page may already have changed.
        property bool pressOnCover: false
        property bool pressOnPicture: false
        onPressedChanged: if (pressed) {
            pressOnCover = root.overVideoCover(point.scenePosition)
            pressOnPicture = root.pictureContains(point.scenePosition)
        }
        onTapped: (eventPoint, button) => {
            const p = eventPoint.position
            // A transport button can enter fullscreen before this handler sees
            // release. Its press still belongs to the transport, not the newly
            // enlarged picture underneath it.
            if (pressOnCover || !pressOnPicture) return
            if (root.page !== "min" && root.page !== "pro" && root.page !== "node" && !root.fullscreen) return
            if (dialogs.dialog !== "" || !veyra.hasSource) return
            if (root.fullscreen && root.quickPanelShown && ((root.proPage && root.proPage.overlayContains(p.x, p.y)) || (root.nodePage && root.nodePage.overlayContains(p.x, p.y)))) return
            // Do not re-test geometry on release: a picture double click may
            // already have left fullscreen before this second tap restores play.
            root.contentItem.forceActiveFocus()
            if (veyra.isCapture || veyra.duration <= 0) return
            if (veyra.protectionDrawShape.length > 0 || veyra.exclusionOverlayVisible || veyra.compareMode === 2) return
            if (pictureTap.tapCount <= 2) veyra.togglePlayPause()
        }
    }
    TapHandler {
        enabled: !root.fullLocked
        property bool pressOnCover: false
        property bool pressOnPicture: false
        onPressedChanged: if (pressed) {
            pressOnCover = root.overVideoCover(point.scenePosition)
            pressOnPicture = root.pictureContains(point.scenePosition)
        }
        onDoubleTapped: (eventPoint, button) => {
            const p = eventPoint.position
            if (pressOnCover || !pressOnPicture) return
            if (root.fullscreen) {
                if (root.quickPanelShown && ((root.proPage && root.proPage.overlayContains(p.x, p.y)) || (root.nodePage && root.nodePage.overlayContains(p.x, p.y)))) return
                root.toggleFullscreen()
                return
            }
            if (root.page !== "min" && root.page !== "pro" && root.page !== "node") return
            if (dialogs.dialog !== "" || !veyra.hasSource) return
            if (veyra.protectionDrawShape.length > 0 || veyra.exclusionOverlayVisible || veyra.compareMode === 2) return
            if (p.x < videoHost.x || p.y < videoHost.y || p.x > videoHost.x + videoHost.width
                || p.y > videoHost.y + videoHost.height) return
            root.toggleFullscreen()
        }
    }
    // A click on the picture of a PC stream takes the keyboard and mouse back after a release
    // (Ctrl+Alt+Shift+Z). While captured the clicks belong to the host and never get here.
    TapHandler {
        enabled: veyra.moonlight && veyra.moonlight.state.streaming === true && !veyra.moonlightCaptured && dialogs.dialog === ""
        property bool pressOnCover: false
        property bool pressOnPicture: false
        onPressedChanged: if (pressed) {
            pressOnCover = root.overVideoCover(point.scenePosition)
            pressOnPicture = root.pictureContains(point.scenePosition)
        }
        onTapped: eventPoint => {
            const p = eventPoint.position
            if (pressOnCover || !pressOnPicture) return
            if (root.page !== "min" && root.page !== "pro" && root.page !== "node") return
            if (p.x < videoHost.x || p.y < videoHost.y || p.x > videoHost.x + videoHost.width
                || p.y > videoHost.y + videoHost.height) return
            veyra.moonlightCapture(true)
        }
    }
    readonly property bool ps5InputLocked: !!veyra.ps5Input &&
        (veyra.ps5Input.ps5Captured || veyra.ps5Input.xboxCaptured || veyra.ps5Input.previewing)
    readonly property bool ps5KeyboardReady: !!veyra.ps5Input && veyra.ps5Input.ps5KeyboardEnabled &&
        ((veyra.ps5.active === true && veyra.ps5.viewOnly !== true) ||
         (veyra.ps5Control.state === "connected" && veyra.isCapture))
    readonly property bool xboxMappingSource: veyra.sourceKind === "xbox" ||
        (veyra.sourceKind === "capture" && veyra.xboxControl?.state === "connected")
    readonly property bool xboxKeyboardReady: xboxMappingSource && veyra.ps5Input?.xboxKeyboardEnabled === true &&
        (veyra.sourceKind === "xbox" ? veyra.xbox?.state?.stream?.state === "streaming" && veyra.xbox.state.gamepad !== false
            : veyra.xboxControl?.state === "connected")
    readonly property bool controllerEntryAvailable: !!veyra.ps5Input
        && (veyra.ps5Control?.available === true || veyra.xboxControl?.available === true)
        && ["ps5", "xbox", "capture"].indexOf(veyra.sourceKind) >= 0
        && !root.ps5InputLocked && !veyra.moonlightCaptured && !root.onboardingActive
    function controllerOptions() {
        if (dialogs.dialog === "ps5") return {platform: "ps5", captureOnly: false}
        if (dialogs.dialog === "xbox") return {platform: "xbox", captureOnly: dialogs.xboxHostPicker}
        const xbox = veyra.sourceKind === "xbox" || veyra.xboxControl?.state === "connected"
            || (veyra.xboxControl?.enabled === true && veyra.ps5Control?.enabled !== true)
        return {platform: xbox ? "xbox" : "ps5",
            captureOnly: veyra.sourceKind !== "ps5" && veyra.sourceKind !== "xbox"}
    }
    function toggleControllerPanel() { controllerPanel.toggle(root.controllerOptions()) }
    onXboxMappingSourceChanged: if (dialogs.dialog === "" && !controllerPanel.opened)
        veyra.ps5Input?.selectPlatform(xboxMappingSource)
    readonly property bool consoleKeymapOnVideo: veyra.hasSource &&
        (root.page === "min" || root.page === "pro" || root.page === "node") &&
        (root.ps5KeyboardReady || root.xboxKeyboardReady || root.ps5InputLocked)
    Binding {
        target: veyra.ps5Input
        property: "quickReferenceEnabled"
        value: root.consoleKeymapOnVideo && !veyra.moonlightCaptured && dialogs.dialog === ""
        when: !!veyra.ps5Input
    }
    Binding {
        target: veyra.ps5Input
        property: "quickReferenceOpen"
        value: consoleKeymap.referenceOpen && !consoleKeymap.suppressed
        when: !!veyra.ps5Input
    }
    TapHandler {
        enabled: (root.ps5KeyboardReady || root.xboxKeyboardReady) && !root.ps5InputLocked && dialogs.dialog === ""
        onTapped: eventPoint => {
            if (root.page !== "min" && root.page !== "pro" && root.page !== "node") return
            if (root.overVideoCover(eventPoint.scenePosition) || !root.pictureContains(eventPoint.scenePosition)) return
            if (veyra.protectionDrawShape.length > 0 || veyra.exclusionOverlayVisible || screenCrop.editing) return
            if (root.xboxKeyboardReady) veyra.xboxCaptureKeyboard()
            else veyra.ps5CaptureKeyboard()
        }
    }
    ConsoleKeymapOverlay {
        id: consoleKeymap
        anchors.fill: parent
        anchors.rightMargin: root.controllerInset
        z: 92
        input: veyra.ps5Input
        xbox: root.xboxMappingSource
        active: root.consoleKeymapOnVideo
        locked: root.ps5InputLocked
        suppressed: dialogs.dialog !== "" || veyra.moonlightCaptured
        onEditRequested: dialogs.openPs5Mapping(root.xboxMappingSource, "bindings", consoleKeymap.showDriving)
    }
    Connections {
        target: veyra.ps5Input
        function onApplicationHotkeyRequested(chord) {
            if (chord === "Ctrl+Alt+M" && veyra.perfDiagnostics && veyra.perfDiagnostics.state === "recording") veyra.perfDiagnostics.mark()
            if (chord === veyra.shortcuts.screenshot) veyra.takeScreenshot()
            if (chord === veyra.shortcuts.record) veyra.toggleRecording("shortcut")
            if (chord === veyra.shortcuts.replay) veyra.saveReplay("shortcut")
            if (root.ps5InputLocked && root.playbackShortcutInputAllowed && chord === veyra.shortcuts.toggleGameSub)
                root.toggleGameSub()
            if (root.ps5InputLocked && root.playbackShortcutInputAllowed && chord === veyra.shortcuts.toggleNpcMode)
                root.toggleNpcMode()
            if (chord === veyra.shortcuts.fullscreenStats && root.fullscreen && dialogs.dialog === "" && !screenCrop.editing)
                veyra.setPreference("fullscreenFrameStats", !veyra.preferences.fullscreenFrameStats)
            // Enhancement hotkeys reach here only when rebound to a chord the capture
            // forwards (F7-F10); the Ctrl+Alt defaults go to the console instead.
            if (root.ps5InputLocked && root.playbackShortcutInputAllowed && !root.fullLocked)
                for (const id of root.enhanceHotkeyIds)
                    if (chord === veyra.shortcuts[id]) root.runEnhanceHotkey(id)
        }
    }

    // Stream statistics on and off. While a PC stream has the keyboard, the capture filter sees the keys
    // first and toggles the same switch.
    Shortcut {
        sequence: "Ctrl+Alt+Shift+S"
        enabled: veyra.ps5VideoActive || (veyra.moonlight && veyra.moonlight.state.streaming === true)
                 || (veyra.xbox && veyra.xbox.state.streaming === true)
        onActivated: veyra.moonlightStatsVisible = !veyra.moonlightStatsVisible
    }
    // PS5 voice chat: mute or unmute the PC microphone without reconnecting.
    Shortcut {
        sequence: "Ctrl+Alt+Shift+M"
        enabled: veyra.sourceKind === "ps5" && veyra.ps5.active === true && veyra.ps5.mic === true
        onActivated: veyra.ps5ToggleMicMute()
    }
    Shortcut {
        sequence: "Ctrl+Alt+F1"
        enabled: !!veyra.ps5Input && !root.ps5InputLocked && !veyra.moonlightCaptured
        onActivated: root.toggleControllerPanel()
    }

    ControllerPanelWindow {
        id: controllerPanel
        owner: root
        bridge: veyra
        onCaptureSettingsRequested: dialogs.open("capture")
        onCaptureFocusRequested: {
            if (dialogs.dialog !== "") dialogs.close()
            root.requestActivate()
        }
        onStreamStarted: {
            if (dialogs.dialog === "ps5" || dialogs.dialog === "xbox") dialogs.close()
            if (root.page === "home") root.goPage("min")
            else if (root.page === "set") root.goPage("pro")
        }
        onStartKeyboardRequested: xbox => {
            consoleCaptureStart.xbox = xbox
            consoleCaptureStart.attempts = 0
            consoleCaptureStart.restart()
        }
        onOpenedChanged: if (!opened && !root.ps5InputLocked)
            veyra.ps5Input?.selectPlatform(root.xboxMappingSource)
    }

    // Windows hands focus back to the player after clicking a native tool
    // window. The bridge still verifies foreground ownership before capture.
    Timer {
        id: consoleCaptureStart
        interval: 20
        repeat: true
        property bool xbox: false
        property int attempts: 0
        onTriggered: {
            if (!controllerPanel.opened || !controllerPanel.connected || controllerPanel.xbox !== xbox) {
                stop()
                return
            }
            const grabbed = xbox ? veyra.xboxCaptureKeyboard() : veyra.ps5CaptureKeyboard()
            if (grabbed) stop()
            else if (++attempts >= 10) {
                stop()
                toast.show(qsTr("点击画面开始键鼠控制"), false)
            }
        }
    }

    StreamHud {
        id: streamHud
        x: 16
        y: root.fullscreen ? 16 : 52
        z: 90
    }
    PlaylistWindow {
        id: playlistWindow
        owner: root
        playlist: veyra.playlist
        hasRecentFiles: veyra.recentFiles.length > 0
        toggleShortcut: veyra.shortcuts.playlist || "Ctrl+P"
        pinned: veyra.preferences.playlistPinned === true
        savedWidth: Number(veyra.preferences.playlistWidth || 500)
        savedHeight: Number(veyra.preferences.playlistHeight || 600)
        onPinnedToggled: on => veyra.setPreference("playlistPinned", on)
        onSizeSaved: (w, h) => {
            veyra.setPreference("playlistWidth", w)
            veyra.setPreference("playlistHeight", h)
        }
        onAddFiles: veyra.addPlaylistFilesDialog()
        onAddFolder: veyra.addPlaylistFolderDialog()
        onClearRecentFiles: veyra.clearRecentFiles()
    }
    NrTuningWindow {
        id: nrTuningWindow
        owner: root
        pinned: veyra.preferences.nrStudioPinned === true
        savedWidth: Number(veyra.preferences.nrStudioWidth || 1060)
        savedHeight: Number(veyra.preferences.nrStudioHeight || 740)
        onPinnedToggled: on => veyra.setPreference("nrStudioPinned", on)
        onSizeSaved: (w, h) => {
            veyra.setPreference("nrStudioWidth", w)
            veyra.setPreference("nrStudioHeight", h)
        }
    }
    FullscreenBar {
        id: fullBar
        owner: root
        rightInset: root.controllerInset
        controllerPanelAvailable: root.controllerEntryAvailable
        controllerPanelOpen: controllerPanel.opened
        onRequestControllerPanel: Qt.callLater(root.toggleControllerPanel)
        // Windowed cinema: floats 14px inside the picture's bottom edge, matching fullscreen.
        cinema: root.cinema && !root.fullscreen
        pictureBottom: root.maximized ? root.height : root.pictureHeight
        shown: dialogs.dialog === "" && !root.ps5InputLocked && !veyra.moonlightCaptured && !root.onboardingActive && veyra.hasSource && !screenCrop.editing && !root.pillHidden && (root.fullscreen ? root.fullControls && !root.fullLocked
                                                   : root.cinema && root.shownPage === "min"
                                                     && root.leavingPage === "" && dialogs.dialog === ""
                                                     && root.visibility !== Window.Minimized
                                                     && (root.cineControls || fullBar.hovered || fullBar.menuOpen || fullBar.interacting || root.test.fullBar === "shown"))
        onRequestPage: p => { if (root.fullscreen) root.toggleFullscreen(); root.goPage(p) }
        onRequestDialog: k => dialogs.open(k)
        onRequestFullscreen: root.toggleFullscreen()
        onRequestLock: root.toggleLock()
        onRequestHide: root.setPillHidden(true)
        onRequestPlaylist: playlistWindow.toggle()
        onRequestMove: if (!root.fullscreen && !root.maximized) root.startSystemMove()
        onActivity: root.pointerActivity()
    }
    // The cinema / fullscreen pill can be hidden for games (capture card, streams); the
    // dock's eye brings it back. Remembered across sessions.
    readonly property bool pillHidden: veyra.preferences.cinePillHidden === true
    function setPillHidden(hidden) {
        veyra.setPreference("cinePillHidden", hidden)
        toast.show(hidden ? qsTr("播放条已隐藏 · 鼠标移到顶部，点胶囊里的眼睛可重新打开") : qsTr("播放条已显示"), false)
    }
    function toggleLock() {
        fullLocked = !fullLocked
        if (fullLocked) dock.opened = false
        else { fullControls = true; fullHide.restart() }
        toast.show(fullLocked ? qsTr("已锁定全屏 · Ctrl+L 解锁，Esc 退出全屏") : qsTr("已解锁全屏"), false)
        veyra.logUi("ui-fullscreen", "locked=" + fullLocked + " shortcut=Ctrl+L")
    }
    // Subtitles keep clear of the slim floating island when visible.
    Binding { target: veyra; property: "subtitleBottomInset"; value: fullBar.shown ? (fullBar.barHeight + (root.fullscreen ? 24 : 18)) : 0 }
    readonly property bool capturingShortcut: !!root.settingsPage && root.settingsPage.visible && root.settingsPage.capturingKey !== ""
    readonly property bool playbackShortcutInputAllowed: !root.onboardingActive && !screenCrop.editing && dialogs.dialog === ""
        && !root.capturingShortcut
    readonly property bool playlistActionEnabled: root.playbackShortcutInputAllowed
        && !root.fullLocked && !root.ps5InputLocked && !veyra.moonlightCaptured
    // Enhancement hotkeys (preset, frame generation, SR, NR, compare). While the
    // keyboard is handed to a PS5 / Xbox / PC stream the keys belong to the
    // stream, so only a chord the capture forwards (F7-F10) reaches the handler
    // above. Typing in a text field of any Veyra window keeps its keys
    // (AltGr letters such as ś/ń/ć are Ctrl+Alt chords).
    readonly property var enhanceHotkeyIds: ["presetNext", "presetPrev", "fgMultiplierCycle", "fgToggle", "srToggle", "nrToggle", "compareToggle"]
    readonly property bool enhanceHotkeysAllowed: root.playbackShortcutInputAllowed && !root.fullLocked
        && !root.keyInText && !veyra.textInputFocused && !root.ps5InputLocked && !veyra.moonlightCaptured
    function runEnhanceHotkey(id) {
        switch (id) {
        case "presetNext": veyra.cyclePreset(1); break
        case "presetPrev": veyra.cyclePreset(-1); break
        case "fgMultiplierCycle": veyra.cycleFgMultiplier(); break
        case "fgToggle": veyra.toggleFgHotkey(); break
        case "srToggle": veyra.toggleSrHotkey(); break
        case "nrToggle": veyra.toggleNrHotkey(); break
        case "compareToggle": veyra.toggleCompare(); break
        }
    }
    function toggleNpcMode() {
        veyra.gameSubNpcMode = veyra.gameSubNpcMode === 1 ? 0 : 1
        toast.show(qsTr("路人字幕匹配") + " · " + (veyra.gameSubNpcMode === 1 ? qsTr("标准") : qsTr("低误报")), false)
    }
    function toggleGameSub() {
        veyra.gameSubEnabled = !veyra.gameSubEnabled
        toast.show(qsTr("游戏字幕增强") + " · " + (veyra.gameSubEnabled ? qsTr("已开启") : qsTr("已关闭")), false)
    }
    // Rebindable (设置 → 快捷键); the hold-to-compare key is handled by the bridge's
    // application event filter because it needs the key release too.
    // A focused control keeps its own keys: buttons, switches and selects accept
    // Space/Enter as ShortcutOverride (Keyboard.js), text fields their typing.
    // Tab moves between focusable controls once one has focus; with nothing
    // focused the mode shortcut keeps it, as before. Up/Down stay in a text field.
    readonly property bool keyInFocusChain: !!root.activeFocusItem && root.activeFocusItem.activeFocusOnTab === true
    readonly property bool keyInText: K.isTextInput(root.activeFocusItem)
    Shortcut { sequence: veyra.shortcuts.playPause; enabled: !screenCrop.editing && !root.capturingShortcut; onActivated: veyra.togglePlayPause() }
    Shortcut { sequence: veyra.shortcuts.fullscreen; enabled: dialogs.dialog === "" && !root.capturingShortcut; onActivated: root.toggleFullscreen() }
    Shortcut {
        sequence: veyra.shortcuts.fullscreenStats
        enabled: root.fullscreen && dialogs.dialog === "" && !screenCrop.editing && !root.capturingShortcut
        onActivated: veyra.setPreference("fullscreenFrameStats", !veyra.preferences.fullscreenFrameStats)
    }
    Shortcut { sequence: veyra.shortcuts.screenshot; enabled: !root.capturingShortcut; onActivated: veyra.takeScreenshot() }
    Shortcut { sequence: veyra.shortcuts.record; autoRepeat: false; enabled: !root.capturingShortcut; onActivated: veyra.toggleRecording("shortcut") } // a held key must not toggle at the repeat rate
    Shortcut { sequence: veyra.shortcuts.replay; autoRepeat: false; enabled: !root.capturingShortcut; onActivated: veyra.saveReplay("shortcut") }
    Shortcut {
        sequence: veyra.shortcuts.toggleGameSub || ""
        context: Qt.WindowShortcut
        autoRepeat: false
        enabled: root.playbackShortcutInputAllowed && !root.ps5InputLocked && !veyra.moonlightCaptured
        onActivated: root.toggleGameSub()
    }
    Shortcut {
        sequence: veyra.shortcuts.toggleNpcMode
        context: Qt.WindowShortcut
        autoRepeat: false
        enabled: root.playbackShortcutInputAllowed && !root.ps5InputLocked && !veyra.moonlightCaptured
        onActivated: root.toggleNpcMode()
    }
    Shortcut {
        sequence: veyra.shortcuts.toggleMode
        enabled: dialogs.dialog === "" && !root.capturingShortcut && !(root.keyInFocusChain && String(sequence).toLowerCase() === "tab")
        onActivated: root.goPage(root.page === "min" ? "pro" : "min")
    }
    Shortcut { sequences: ["F11", "Alt+Return", "Alt+Enter"]; onActivated: root.toggleFullscreen() }
    Shortcut {
        sequence: "Esc"
        // An open dialog takes Esc itself (DialogLayer) and closes first.
        enabled: root.fullscreen && !screenCrop.editing && !maskInput.moving && !dialogs.captureGuideOpen && dialogs.dialog === ""
        onActivated: {
            // Visible editing operations own the first Escape. Hidden pages and
            // the hidden playlist must never compete with fullscreen's shortcut.
            if (root.quickPanelShown && veyra.protectionDrawShape.length > 0)
                veyra.beginProtectionDraw("")
            else if (root.quickPanelShown && root.page === "node" && root.nodePage &&
                     (root.nodePage.wireFrom >= 0 || root.nodePage.marked.length > 0))
                root.nodePage.clearSelection()
            else root.toggleFullscreen()
        }
    }
    // Home: the fullscreen quick-adjust panel, from 极简 or 专业 (list or node view).
    Shortcut {
        sequence: "Home"
        enabled: root.fullscreen && !root.fullLocked && dialogs.dialog === "" &&
                 (root.page === "min" || root.page === "pro" || root.page === "node")
        onActivated: root.toggleQuickPanel()
    }
    // Rebindable playback, volume, episode, rotation, open & subtitle shortcuts (Issue #116).
    Shortcut { sequence: veyra.shortcuts.seekBack || ""; enabled: !screenCrop.editing && dialogs.dialog === "" && !root.capturingShortcut; onActivated: veyra.seekBy(-5) }
    Shortcut { sequence: veyra.shortcuts.seekForward || ""; enabled: !screenCrop.editing && dialogs.dialog === "" && !root.capturingShortcut; onActivated: veyra.seekBy(5) }
    // Arrows in a text field move its cursor, not the volume.
    Shortcut { sequence: veyra.shortcuts.volumeUp || ""; enabled: !dialogs.captureGuideOpen && dialogs.dialog === "" && !root.keyInText && !root.capturingShortcut; onActivated: veyra.volume = Math.min(veyra.maximumVolume, veyra.volume + 0.05) }
    Shortcut { sequence: veyra.shortcuts.volumeDown || ""; enabled: !dialogs.captureGuideOpen && dialogs.dialog === "" && !root.keyInText && !root.capturingShortcut; onActivated: veyra.volume = Math.max(0, veyra.volume - 0.05) }
    Shortcut { sequence: veyra.shortcuts.mute || ""; enabled: !screenCrop.editing && dialogs.dialog === "" && !root.capturingShortcut; onActivated: veyra.muted = !veyra.muted }
    Shortcut { sequence: veyra.shortcuts.prevTrack || ""; autoRepeat: false; enabled: root.playlistActionEnabled; onActivated: veyra.playAdjacentTrack(-1) }
    Shortcut { sequence: veyra.shortcuts.nextTrack || ""; autoRepeat: false; enabled: root.playlistActionEnabled; onActivated: veyra.playAdjacentTrack(1) }
    Shortcut { sequence: veyra.shortcuts.rotateVideo || ""; autoRepeat: false; enabled: !screenCrop.editing && dialogs.dialog === "" && !root.capturingShortcut; onActivated: veyra.rotatePictureClockwise() }
    // Opening a file, a URL or another page waits until the dialog is closed;
    // export leaves fullscreen first like the dock does, so the page is seen.
    Shortcut { sequence: veyra.shortcuts.openFile || ""; enabled: dialogs.dialog === "" && !root.capturingShortcut; onActivated: veyra.openFileDialog() }
    Shortcut { sequence: veyra.shortcuts.openUrl || ""; enabled: dialogs.dialog === "" && !root.capturingShortcut; onActivated: veyra.openNetworkDialog() }
    Shortcut {
        sequence: veyra.shortcuts.exportPage || ""
        enabled: dialogs.dialog === "" && !root.capturingShortcut
        onActivated: {
            if (root.fullscreen && root.page !== "exp") root.toggleFullscreen()
            root.goPage("exp")
        }
    }
    Shortcut {
        objectName: "open-playlist-shortcut"
        sequence: veyra.shortcuts.playlist
        autoRepeat: false
        enabled: root.playlistActionEnabled
        onActivated: playlistWindow.toggle()
    }
    Shortcut {
        sequence: veyra.shortcuts.lock
        enabled: root.fullscreen && !root.capturingShortcut
        onActivated: root.toggleLock()
    }
    // Subtitle keys: rebindable B/Z/X/T/Y + fixed Shift+Z/Shift+X coarse ±1 s nudge.
    Shortcut { sequence: veyra.shortcuts.subtitleToggle || ""; enabled: !root.capturingShortcut; onActivated: veyra.toggleSubtitles() }
    Shortcut { sequence: veyra.shortcuts.subtitleDelayBack || ""; enabled: !root.capturingShortcut; onActivated: veyra.nudgeSubtitle(-50) }
    Shortcut { sequence: "Shift+Z"; enabled: !root.capturingShortcut; onActivated: veyra.nudgeSubtitle(-1000) }
    Shortcut { sequence: veyra.shortcuts.subtitleDelayForward || ""; enabled: !root.capturingShortcut; onActivated: veyra.nudgeSubtitle(50) }
    Shortcut { sequence: "Shift+X"; enabled: !root.capturingShortcut; onActivated: veyra.nudgeSubtitle(1000) }
    Shortcut { sequence: veyra.shortcuts.subtitleCyclePrimary || ""; enabled: !root.capturingShortcut; onActivated: veyra.cycleSubtitle(false) }
    Shortcut { sequence: veyra.shortcuts.subtitleCycleSecondary || ""; enabled: !root.capturingShortcut; onActivated: veyra.cycleSubtitle(true) }
    // Enhancement hotkeys: one press, one change (each rebuilds the enhancement graph).
    Shortcut { objectName: "hotkey-presetNext"; sequence: veyra.shortcuts.presetNext || ""; autoRepeat: false; enabled: root.enhanceHotkeysAllowed; onActivated: root.runEnhanceHotkey("presetNext") }
    Shortcut { objectName: "hotkey-presetPrev"; sequence: veyra.shortcuts.presetPrev || ""; autoRepeat: false; enabled: root.enhanceHotkeysAllowed; onActivated: root.runEnhanceHotkey("presetPrev") }
    Shortcut { objectName: "hotkey-fgMultiplierCycle"; sequence: veyra.shortcuts.fgMultiplierCycle || ""; autoRepeat: false; enabled: root.enhanceHotkeysAllowed; onActivated: root.runEnhanceHotkey("fgMultiplierCycle") }
    Shortcut { objectName: "hotkey-fgToggle"; sequence: veyra.shortcuts.fgToggle || ""; autoRepeat: false; enabled: root.enhanceHotkeysAllowed; onActivated: root.runEnhanceHotkey("fgToggle") }
    Shortcut { objectName: "hotkey-srToggle"; sequence: veyra.shortcuts.srToggle || ""; autoRepeat: false; enabled: root.enhanceHotkeysAllowed; onActivated: root.runEnhanceHotkey("srToggle") }
    Shortcut { objectName: "hotkey-nrToggle"; sequence: veyra.shortcuts.nrToggle || ""; autoRepeat: false; enabled: root.enhanceHotkeysAllowed; onActivated: root.runEnhanceHotkey("nrToggle") }
    Shortcut { objectName: "hotkey-compareToggle"; sequence: veyra.shortcuts.compareToggle || ""; autoRepeat: false; enabled: root.enhanceHotkeysAllowed; onActivated: root.runEnhanceHotkey("compareToggle") }

    // Toasts: a refused edit, a finished export, a failed open.
    UpdateBanner {
        id: updateBanner
        z: 35
        anchors.top: parent.top
        anchors.topMargin: 12
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(500, root.width - 32)
        onOpenRequested: {
            root.settingsSection = "about"
            if (root.settingsPage) root.settingsPage.section = "about"
            root.goPage("set")
        }
    }
    Connections {
        target: veyra.updates
        function onUpdateAvailable(version) { updateBanner.show(version) }
    }
    // pages.css .canvas-toast: top 12px, padding 7px 12px, from translate -8px and
    // opacity 0; .on: opacity .2s, translate .45s --spring; hidden after 2600 ms.
    Rectangle {
        id: toast
        // Under the dock (z 40): an opened dock stays usable over a toast.
        z: 30
        property string message: ""
        property bool isError: false
        property bool isWarning: false
        property bool on: false
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 12
        // Over the picture: cut out of the video window.
        objectName: "videoCover"
        property real coverRadius: 9
        width: Math.min(toastText.implicitWidth + 24 + 2, root.width - 48)
        height: toastText.implicitHeight + 14 + 2
        radius: 9
        color: toast.isError ? "#2A1414" : toast.isWarning ? "#302315" : "#132218"
        border.width: 1
        border.color: toast.isError ? Qt.rgba(1, 0.365, 0.365, 0.4)
                     : toast.isWarning ? Theme.warn : Qt.rgba(0.239, 0.863, 0.518, 0.35)
        opacity: on ? 1 : 0
        visible: opacity > 0.01
        transform: Translate { id: toastShift; y: toast.on ? 0 : -8
            Behavior on y { NumberAnimation { duration: Theme.d(450); easing.bezierCurve: Theme.spring } } }
        Behavior on opacity { NumberAnimation { duration: Theme.d(200) } }
        function show(message, error, warning = false) {
            toast.message = message
            toast.isError = error
            toast.isWarning = warning
            toast.on = true
            toastTimer.restart()
        }
        Timer { id: toastTimer; interval: toast.isWarning ? 6500 : 2600; onTriggered: toast.on = false }
        Text {
            id: toastText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, root.width - 72)
            text: toast.message
            color: toast.isError ? "#FFC9C9" : toast.isWarning ? "#FFE3B6" : "#BDF3D2"
            font.family: Theme.fontUi
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
        }
    }

    // Runtime backend warning banner (binds veyra.backendWarning): dismissible per message.
    Rectangle {
        id: backendWarningBanner
        objectName: "videoCover"
        property real coverRadius: 10
        property string dismissedText: ""
        readonly property string warningText: veyra.backendWarning || ""
        onWarningTextChanged: if (warningText !== dismissedText) dismissedText = ""
        z: 32
        visible: warningText.length > 0 && warningText !== dismissedText && !root.fullscreen && dialogs.dialog === ""
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 14 + root.topChromeInset
        width: Math.min(640, root.videoAreaWidth - 48)
        height: warnRow.implicitHeight + 14
        radius: 10
        color: "#2D2114"
        border.width: 1
        border.color: Theme.warn
        RowLayout {
            id: warnRow
            anchors.fill: parent
            anchors.leftMargin: 12; anchors.rightMargin: 8; anchors.topMargin: 6; anchors.bottomMargin: 6
            spacing: 8
            VIcon { name: "info"; size: 15; color: Theme.warn }
            Text {
                objectName: "backend-warning-text"
                Layout.fillWidth: true
                text: backendWarningBanner.warningText
                color: "#FFE3B6"
                font.family: Theme.fontUi; font.pixelSize: 12
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
            VButton {
                objectName: "backend-warning-dismiss"
                icon: true; ghost: true; iconName: "x"; tip: qsTr("知道了")
                implicitWidth: 24; implicitHeight: 24
                onClicked: backendWarningBanner.dismissedText = backendWarningBanner.warningText
            }
        }
    }
    // Live applying pill (binds veyra.applying): clear feedback during graph rebuilds.
    Rectangle {
        id: applyingPill
        objectName: "videoCover"
        property real coverRadius: 9
        z: 32
        visible: veyra.applying === true && veyra.running === true && !root.fullscreen && dialogs.dialog === ""
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: 16
        anchors.topMargin: 14 + root.topChromeInset
        width: applyingRow.implicitWidth + 20
        height: applyingRow.implicitHeight + 10
        radius: 9
        color: Theme.dialog
        border.width: 1
        border.color: Theme.accent
        Row {
            id: applyingRow
            anchors.centerIn: parent
            spacing: 7
            VSpinner { size: 13; anchors.verticalCenter: parent.verticalCenter }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("正在应用画质设置…")
                color: Theme.t1
                font.family: Theme.fontUi; font.pixelSize: 12
            }
        }
    }

    Rectangle {
        id: blackScreenStandbyPill
        objectName: "black-screen-standby-pill"
        readonly property bool videoCover: true
        property real coverRadius: 16
        readonly property real maxTextWidth: Math.max(120, videoHost.width - 48 - 32 - 16 - 10)
        z: 32
        visible: veyra.blackScreenPaused === true && videoHost.width > 0 && videoHost.height > 0 && (root.page === "min" || root.page === "pro" || root.page === "node" || root.page === "exp") && dialogs.dialog === "" && !veyra.networkHolding
        readonly property real defaultBottomMargin: Math.min(96, Math.max(20, Math.round(videoHost.height * 0.12)))
        readonly property real barClearance: fullBar.shown ? (fullBar.barHeight + (root.fullscreen ? 28 : 24)) : 0
        anchors.horizontalCenter: videoHost.horizontalCenter
        anchors.bottom: videoHost.bottom
        anchors.bottomMargin: Math.min(Math.max(12, videoHost.height - height - 12), Math.max(defaultBottomMargin, barClearance))
        width: standbyRow.implicitWidth + 32
        height: Math.max(40, standbyText.height + 20)
        radius: coverRadius
        color: Theme.shade(22, 22, 26, 0.92)
        border.width: 1
        border.color: Theme.stroke2
        Row {
            id: standbyRow
            anchors.centerIn: parent
            spacing: 10
            VIcon {
                anchors.verticalCenter: parent.verticalCenter
                name: "pause"
                size: 14
                color: Theme.t2
            }
            Text {
                id: standbyText
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, blackScreenStandbyPill.maxTextWidth)
                wrapMode: Text.WordWrap
                text: qsTr("黑屏待机 · 已暂停处理，画面恢复后自动继续")
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
            }
        }
    }

    // 性能诊断 (设置 → 性能 / 关于): the dialog, a timer pill while it records, and
    // Ctrl+Alt+M to mark a stutter. The pill is a video cover: over a fullscreen
    // picture its hole forces system composition, so the recording would measure
    // a slower path than normal playback. In fullscreen it only shows together
    // with the controls (which cover the picture anyway); automation is quiet.
    PerfDiagnosticsDialog { id: perfDialog }
    Rectangle {
        id: perfPill
        objectName: "videoCover"
        property real coverRadius: 9
        readonly property var diag: veyra.perfDiagnostics
        readonly property bool recording: diag && diag.state === "recording"
        readonly property bool finished: diag && (diag.state === "analyzing" || diag.state === "done")
        readonly property bool overPicture: root.fullscreen && (!root.fullControls || root.fullLocked)
        z: 31
        visible: (recording || finished) && !(diag && diag.quiet) && !overPicture
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: 10
        anchors.rightMargin: 16 + root.controllerInset
        width: perfPillRow.implicitWidth + 20
        height: perfPillRow.implicitHeight + 12
        radius: 9
        color: "#1C1A26"
        border.width: 1
        border.color: recording ? Qt.rgba(1, 0.365, 0.42, 0.55) : Theme.stroke2
        function clock(seconds) {
            const s = Math.max(0, Math.floor(seconds))
            return String(Math.floor(s / 60)).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0")
        }
        Row {
            id: perfPillRow
            anchors.centerIn: parent
            spacing: 8
            Rectangle { width: 8; height: 8; radius: 4; anchors.verticalCenter: parent.verticalCenter
                        color: perfPill.recording ? "#FF5D6C" : "#3DDC84"; visible: perfPill.recording || perfPill.diag.state === "done" }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                color: "#ECEAF2"; font.family: Theme.fontUi; font.pixelSize: 12
                text: !perfPill.diag ? ""
                      : perfPill.recording ? qsTr("诊断记录中 %1 / %2 · Ctrl+Alt+M 标记").arg(perfPill.clock(perfPill.diag.elapsedSeconds)).arg(perfPill.clock(perfPill.diag.durationSeconds))
                      : perfPill.diag.state === "analyzing" ? qsTr("诊断：正在分析…")
                      : qsTr("诊断完成 · 查看结果")
            }
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: perfDialog.open()
        }
    }
    Shortcut {
        sequence: "Ctrl+Alt+M"
        context: Qt.ApplicationShortcut
        enabled: veyra.perfDiagnostics && veyra.perfDiagnostics.state === "recording"
        onActivated: veyra.perfDiagnostics.mark()
    }
    Connections {
        target: veyra.perfDiagnostics
        function onMarked(number) { if (!veyra.perfDiagnostics.quiet) toast.show(qsTr("已标记 #%1").arg(number), false) }
        function onFinished(ok) {
            if (veyra.perfDiagnostics.quiet) return
            toast.show(ok ? qsTr("性能诊断完成，点右上角查看结果") : qsTr("性能诊断已结束，分析没有完成，原始数据已保存"), !ok, ok)
        }
    }

    // RivaTuner, NVIDIA's overlay or GamePP started after Veyra (QmlPlayerBridge): RTSS's
    // OSD is kept out until a restart; the other two cannot be, and froze 2.0 in the field.
    VConfirm {
        id: overlayRestart
        objectName: "overlay-restart-confirm"
        property string kind: "rtss"
        readonly property string product: kind === "nvidia" ? qsTr("NVIDIA 信息浮窗") : qsTr("游戏加加（GamePP）")
        title: kind === "rtss" ? qsTr("检测到 RTSS 屏显服务") : qsTr("检测到 %1").arg(product)
        text: kind === "rtss"
              ? qsTr("检测到 RTSS 屏显服务正在运行。开启兼容绘制需重启 Veyra，重启后 OSD 仅显示在视频上。现在重启吗？当前播放或串流将停止。")
              : qsTr("%1 正在运行。它会同时挂接界面和视频两个画面，可能让 Veyra 卡死；开启兼容绘制需重启 Veyra，重启后界面改用软件绘制，它只作用在视频上。现在重启吗？当前播放或串流将停止。").arg(product)
        acceptText: qsTr("重启")
        rejectText: qsTr("稍后")
        onAccepted: veyra.restartForOverlayCompatibility()
    }

    Connections {
        target: veyra
        function onPlaylistRequested() { onboarding.close(); playlistWindow.open() }
        function onNotice(text, isError) { toast.show(text, isError) }
        function onWarningNotice(text) { toast.show(text, false, true) }
        function onOverlayRestartSuggested(kind) { onboarding.close(); overlayRestart.kind = kind; overlayRestart.open() }
        function onStartupFullscreenRequested() {
            const picturePage = root.page === "pro" || root.page === "min" || root.page === "node"
            if (picturePage && !root.fullscreen && root.visibility !== Window.Minimized &&
                dialogs.dialog === "" && !root.onboardingActive && !overlayRestart.shown)
                root.toggleFullscreen()
        }
        function onNavigate(p) {
            onboarding.close()
            // A dialog key opens the dialog; anything else is a page.
            if (p === "network" || p === "capture" || p === "ps5" || p === "moonlight" || p === "xbox" || p === "screen"
                || p === "subtitle" || p === "translation" || p === "audio" || p === "save" || p === "manage") {
                dialogs.open(p)
                return
            }
            root.goPage(p === "export" ? "exp" : p)
        }
    }

    // The film's aspect drives the window in cinema mode. Reported only: the
    // engine's own values, never an invented ratio.
    Connections {
        target: veyra
        function onSnapshotChanged() {
            if (root.fullscreen && veyra.fullscreenMemorySafe === false) root.toggleFullscreen()
            if (root.testAspect > 0) return
            if (veyra.previewAspect > 0.2 && Math.abs(veyra.previewAspect - root.filmAspect) > 0.02)
                root.fitToFilm(veyra.previewAspect)
        }
        function onCompareChanged() { if(root.testAspect <= 0) root.fitToFilm(veyra.previewAspect) }
    }

    // Motion probe (G0.5, --motion-probe): starts one motion 800 ms after load and logs
    // "motion-probe,<name>,<ms>,<value>" every frame for a second, to line up against the
    // design's curve from shotpage.js ?probe=. Sampled per rendered frame, so the spacing
    // follows the display rate rather than a fixed 10 ms step.
    Loader {
        id: probeSwitch
        active: root.test.motionProbe === "switch"
        x: 40; y: 120; z: 100
        sourceComponent: VSwitch {}
    }
    Loader {
        id: probeSeg
        active: root.test.motionProbe === "seg"
        x: 40; y: 160; z: 100
        sourceComponent: VSeg {
            options: [{ id: "a", label: qsTr("自动") }, { id: "b", label: qsTr("有限 / Limited") }, { id: "c", label: qsTr("完整 / Full") }]
            current: "a"
        }
    }
    Timer {
        running: root.test.motionProbe !== undefined
        interval: 800
        onTriggered: {
            const name = root.test.motionProbe
            if (name === "dock") dock.opened = true
            else if (name === "page") { root.page = "pro"; probe.t0 = Date.now() + 150; probe.running = true; return }
            else if (name === "switch") probeSwitch.item.checked = true
            else if (name === "menu") proPage.openTestMenu("source")
            else if (name === "dialog") dialogs.open("capture")
            else if (name === "seg") { probe.x0 = probeSeg.item.indicatorX; probeSeg.item.current = "c"; probe.x1 = probeSeg.item.targetX }
            probe.t0 = Date.now()
            probe.running = true
        }
    }
    FrameAnimation {
        id: probe
        property real t0: 0
        property real x0: 0
        property real x1: 1
        running: false
        onTriggered: {
            const ms = Date.now() - t0
            const name = root.test.motionProbe
            let v
            if (name === "dock") v = dock.barY
            else if (name === "page") { if (ms < 0) return; v = proPage.probeRise.target.opacity.toFixed(4) + "," + proPage.probeRise.ty.toFixed(3) }
            else if (name === "menu") v = proPage.testMenuScale.toFixed(4)
            else if (name === "dialog") v = dialogs.motionScale.toFixed(4)
            else if (name === "seg") v = ((probeSeg.item.indicatorX - x0) / (x1 - x0)).toFixed(4)
            else if (probeSwitch.item) v = probeSwitch.item.children[0].x - 3
            else return
            console.log("motion-probe," + name + "," + ms + "," + v)
            if (ms > 1000) running = false
        }
    }

    // 设置 → 启动窗口大小: a fixed size or the last one, clamped to the screen
    // and centred. A --size test switch resizes after this, so tests keep theirs.
    function applyStartupSize() {
        const choice = veyra.preferences.windowSize || "1600x1000"
        const text = choice === "last" ? (veyra.preferences.lastWindow || "1600x1000") : choice
        const wh = text.split("x").map(Number)
        if (wh.length !== 2 || !(wh[0] > 0) || !(wh[1] > 0)) return
        // Centred on the monitor the pointer is on when Veyra starts (the one it was
        // launched from), not across the whole desktop.
        const a = veyra.launchScreenAvailable()
        root.width = Math.max(root.minimumWidth, Math.min(wh[0], a.width - 40))
        root.height = Math.max(root.minimumHeight, Math.min(wh[1], a.height - 40))
        root.x = a.x + Math.round((a.width - root.width) / 2)
        root.y = a.y + Math.round((a.height - root.height) / 2)
    }
    onClosing: function(event) {
        if (veyra.updates.portable.installing) {
            event.accepted = false
            dialogs.open("update")
            return
        }
        if (!root.fullscreen && !root.maximized && !root.cinema)
            veyra.rememberWindowSize(root.width, root.height)
    }
    // Per-palette startup intros: ClassicIntro (~1.52s) / LightIntro (~1.48s) run at a
    // clean fixed pace independent of startup music; DuskIntro (~3.26s) keeps its music
    // beat sync. Unloaded cleanly on finish so idle cost stays zero.
    property string introPalette: "classic"
    Component {
        id: classicIntroComp
        ClassicIntro {
            skipText: qsTr("单击或按任意键跳过")
            onFrame: { logoTarget = root.introLogoTarget(); titleTarget = root.introTitleTarget() }
            onRevealHome: homePage.introHold = false
            onFinished: root.endIntro()
        }
    }
    Component {
        id: lightIntroComp
        LightIntro {
            skipText: qsTr("单击或按任意键跳过")
            onFrame: { logoTarget = root.introLogoTarget(); titleTarget = root.introTitleTarget() }
            onRevealHome: homePage.introHold = false
            onFinished: root.endIntro()
        }
    }
    Component {
        id: duskIntroComp
        DuskIntro {
            skipText: qsTr("单击或按任意键跳过")
            musicClock: () => { const s = vyMusic.position(); return s >= 0 ? s * 1000 : -1 }
            onFrame: target = root.introTarget()
            onRevealHome: homePage.introHold = false
            onFinished: root.endIntro()
        }
    }
    Loader {
        id: introLoader
        anchors.fill: parent
        z: 1000
        active: false
        sourceComponent: root.introPalette === "dusk" ? duskIntroComp
                       : root.introPalette === "light" ? lightIntroComp
                       : classicIntroComp
        onLoaded: {
            if (root.introPalette === "dusk") {
                item.target = root.introTarget()
            } else {
                item.logoTarget = root.introLogoTarget()
                item.titleTarget = root.introTitleTarget()
            }
        }
    }
    function introTarget() {
        const w = homePage.wordmarkItem
        return w ? w.mapToItem(introLoader, 0, 0, w.width, w.height) : Qt.rect(0, 0, 0, 0)
    }
    function introLogoTarget() {
        const w = homePage.classicLogoItem
        return w ? w.mapToItem(introLoader, 0, 0, w.width, w.height) : Qt.rect(width / 2 - 64, height * 0.22, 128, 85)
    }
    function introTitleTarget() {
        const w = homePage.classicTitleItem
        return w ? w.mapToItem(introLoader, 0, 0, w.width, w.height) : Qt.rect(width / 2 - 100, height * 0.36, 200, 34)
    }
    function endIntro() {
        const i = introLoader.item
        if (i) veyra.logUi("ui-intro", (i.dismissing ? "dismissed" : "finished") + " palette=" + root.introPalette
                           + " ms=" + Math.round(i.ms) + " frames=" + i.frames
                           + " worstFrameMs=" + Math.round(i.worstFrameMs) + " size=" + root.width + "x" + root.height)
        homePage.introHold = false
        introLoader.active = false
        root.contentItem.forceActiveFocus()
    }
    Connections {
        target: root
        enabled: introLoader.item !== null
        function onFrameSwapped() {
            const i = introLoader.item
            if (!i || i.running || i.dismissing || i.ms !== 0) return
            // Only the legacy dusk intro beat-syncs to startup music; classic & light run at 1.5 s.
            i.followMusic = (root.introPalette === "dusk") && root.musicOn && root.musicSounding
            i.start()
            veyra.logUi("ui-intro", "started palette=" + root.introPalette + " musicSync=" + i.followMusic)
        }
        function onPageChanged() { if (introLoader.item && root.page !== "home") introLoader.item.dismiss() }
    }
    Component.onCompleted: {
        veyra.updates.startAutomaticCheck()
        veyra.gameSubUpdates.automaticCheck()
        applyStartupSize()
        // Open on the configured page: the user's saved preference, or the
        // override a test passes on the command line.
        if (veyra.initialPage.length > 0)
            root.page = veyra.initialPage === "pro" && veyra.nodeMode === 1 ? "node" : veyra.initialPage
        if (root.test.tab !== undefined) {
            root.pendingProTab = root.test.tab
            if (root.proPage) { root.proPage.tab = root.test.tab; root.pendingProTab = "" }
        }
        if (root.testAspect > 0) root.fitToFilm(root.testAspect)
        if (root.test.dialog !== undefined) dialogs.open(root.test.dialog)
        videoHost.syncRect()
        // Independent of animation, palette, reduced motion and initial page. Never restart.
        if (root.musicOn && vyMusic.available && !veyra.hasSource && !veyra.openingSource) {
            vyMusic.prepare(veyra.volume)
            vyMusic.play()
        }
        if (root.test.menu !== undefined) testMenuTimer.start()
        if (root.test.fullBar !== undefined) testFullTimer.start()
        const activePalette = (veyra.preferences.palette === "light" || veyra.preferences.palette === "dusk")
                              ? veyra.preferences.palette : "classic"
        if (veyra.preferences.introAnimation !== false
                && !veyra.reducedMotion && root.page === "home" && Object.keys(root.test).length === 0) {
            root.introPalette = activePalette
            homePage.introHold = true
            introLoader.active = true
        }
    }

    // Startup music plays once, continuing after the intro or without it. Media-open
    // intent or the shared setting/button permanently stops it for this launch.
    readonly property bool musicOn: typeof vyMusic !== "undefined" && veyra.preferences.introMusic === true
    readonly property bool musicSounding: typeof vyMusic !== "undefined" && (vyMusic.state === "loading" || vyMusic.state === "playing")
    function stopStartupMusicForSession() {
        if (typeof vyMusic === "undefined") return
        vyMusic.pause()
        veyra.logUi("ui-music", "stopped for this launch (button)")
    }
    readonly property bool sourceOpen: veyra.hasSource
    onSourceOpenChanged: {
        if (sourceOpen && typeof vyMusic !== "undefined") vyMusic.pause()
        if (sourceOpen && root.cinema && !root.fullscreen) {
            root.cineControls = true
            cineHide.restart()
        }
    }
    // Bottom right of the home page, above the intro too, while the music plays.
    Rectangle {
        id: musicButton
        objectName: "music-toggle"
        z: 1001
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 16
        width: 34
        height: 34
        radius: 17
        visible: root.musicSounding && !veyra.hasSource
        color: musicHover.hovered ? Theme.card3 : (Theme.light ? Qt.rgba(1, 1, 1, 0.84) : Qt.rgba(0, 0, 0, 0.28))
        border.width: 1
        border.color: Theme.stroke2
        VIcon {
            anchors.centerIn: parent
            name: "music"
            size: 16
            color: vyMusic.muted ? Theme.t3 : Theme.t1
        }
        // Muted: the note crossed out.
        Rectangle {
            visible: vyMusic.muted
            anchors.centerIn: parent
            width: 22
            height: 2
            radius: 1
            rotation: -45
            color: Theme.t2
        }
        HoverHandler { id: musicHover; cursorShape: Qt.PointingHandCursor }
        TapHandler {
            onTapped: root.stopStartupMusicForSession()
        }
        ToolTip.visible: musicHover.hovered
        ToolTip.text: qsTr("停止本次启动音乐")
    }
    // The menu anchors on laid-out buttons, so it opens once the page has settled.
    // --full-bar shown|hidden: enter fullscreen with the control window held shown
    // or held hidden, for the present-timing comparison (G2.5).
    Timer { id: testFullTimer; interval: 1500; onTriggered: { root.toggleFullscreen(); if (root.test.fullBar === "hidden") root.fullControls = false } }
    Timer {
        id: testMenuTimer
        interval: 600
        onTriggered: root.test.menu === "min-source" ? minPage.openSourceMenuForTest() : proPage.openTestMenu(root.test.menu)
    }
}
