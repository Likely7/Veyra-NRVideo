// Unified floating control bar window shared by Fullscreen and Minimal (极简) modes.
//
// Because the native D3D12 video HWND renders above the main window's scene graph,
// the floating bar lives in a small owned top-level window. When hidden it is set
// visible=false outright so it never triggers extra composition over fullscreen video.
//
// Both Fullscreen and Minimal share the exact same slim two-tier island geometry
// (64px tall with seek rail, 48px tall for live/capture) floating cleanly inside the
// bottom edge of the picture, eliminating visual fragmentation between the two modes.
import QtQuick
import QtQuick.Window

Window {
    id: win
    objectName: "fullscreenBar"
    required property Window owner
    property bool shown: false
    signal requestPage(string page)
    signal requestDialog(string key)
    signal requestFullscreen()
    signal requestLock()
    signal requestMove()
    signal requestHide()
    signal requestPlaylist()
    property int rightInset: 0
    property bool controllerPanelAvailable: false
    property bool controllerPanelOpen: false
    signal requestControllerPanel()
    // Pointer movement over the bar keeps auto-hide controls awake.
    signal activity()
    readonly property bool hovered: bar.hovered
    readonly property bool menuOpen: bar.menuOpen
    readonly property bool editing: bar.editing
    readonly property bool interacting: bar.interacting
    // Windowed 极简 mode uses the same floating island positioned 14px inside the
    // picture's bottom edge (pictureBottom, owner-relative), matching fullscreen's
    // 20px bottom float.
    property bool cinema: false
    property real pictureBottom: owner.height

    transientParent: owner
    flags: Qt.Tool | Qt.FramelessWindowHint
    onActiveChanged: {
        if (!active && editing) bar.finishEditing()
        else if (active && !interacting) Qt.callLater(function() {
            if (win.active && !win.interacting) owner.requestActivate()
        })
    }
    onInteractingChanged: if (!interacting && active) Qt.callLater(function() {
        if (win.active && !win.interacting) owner.requestActivate()
    })
    onShownChanged: {
        if (!shown && editing) bar.finishEditing()
    }
    color: "transparent"

    // Headroom above the bar for upward VMenu popovers (at most 420px tall).
    readonly property int menuRoom: 440
    readonly property int workspaceWidth: Math.max(0, owner.width - rightInset)
    readonly property bool hasTimeline: veyra.timelineSeekable
    readonly property int barHeight: hasTimeline ? 64 : 48
    // Restrained, balanced floating island width:
    //   Fullscreen seekable: ~54% of viewport, clamped to [640, 960] (never edge-to-edge).
    //   Fullscreen live:     compact capsule capped at 720px.
    //   Minimal seekable:    up to 840px with 16px side breathing room inside the picture.
    //   Minimal live:        up to 680px with 16px side breathing room inside the picture.
    readonly property int barWidth: {
        const avail = Math.max(rightInset > 0 ? 1 : 320, workspaceWidth - (cinema ? 32 : 48))
        if (cinema) {
            const cap = hasTimeline ? 840 : 680
            return Math.min(cap, avail)
        }
        if (hasTimeline) {
            const ideal = Math.round(workspaceWidth * 0.54)
            return Math.min(avail, Math.min(960, Math.max(640, ideal)))
        }
        return Math.min(720, avail)
    }
    width: barWidth
    height: barHeight + menuRoom

    x: {
        const cx = owner.x + Math.round((workspaceWidth - width) / 2)
        const s = owner.screen
        return s ? Math.max(s.virtualX, Math.min(cx, s.virtualX + s.width - width)) : cx
    }
    y: {
        const bottomMargin = cinema ? 14 : 20
        const anchorBottom = cinema ? Math.round(pictureBottom) : owner.height
        return owner.y + anchorBottom - height - bottomMargin
    }

    property real fade: shown ? 1 : 0
    Behavior on fade { NumberAnimation { duration: Theme.d(190); easing.type: Easing.OutCubic } }
    visible: shown || fade > 0.01
    onVisibleChanged: veyra.logUi("ui-fullscreen", "control window visible=" + visible)

    // Keep the native input/render mask tight around the bar, expanding smoothly
    // for hover tips, thumbnail peek previews, and open upward menus.
    readonly property int tipRoom: 52
    readonly property rect hitRect: menuOpen ? Qt.rect(0, 0, width, height)
                                             : bar.seekPreviewOpen ? Qt.rect(0, menuRoom - 128, width, barHeight + 128)
                                             : bar.hovered ? Qt.rect(0, menuRoom - tipRoom, width, barHeight + tipRoom)
                                             : Qt.rect(0, menuRoom, width, barHeight)
    onHitRectChanged: veyra.setWindowMask(win, hitRect)
    Component.onCompleted: veyra.setWindowMask(win, hitRect)

    CineBar {
        id: bar
        x: 0
        y: win.menuRoom
        width: win.width
        height: win.barHeight
        fullscreen: !win.cinema
        hasTimeline: win.hasTimeline
        menuBottomLimit: win.menuRoom - 12
        opacity: win.fade
        transform: Translate { y: (1 - win.fade) * 14 }
        onRequestPage: p => win.requestPage(p)
        onRequestDialog: k => win.requestDialog(k)
        onRequestFullscreen: win.requestFullscreen()
        onRequestLock: win.requestLock()
        onRequestMove: win.requestMove()
        onRequestHide: win.requestHide()
        onRequestPlaylist: win.requestPlaylist()
        controllerPanelAvailable: win.controllerPanelAvailable
        controllerPanelOpen: win.controllerPanelOpen
        onRequestControllerPanel: win.requestControllerPanel()
        HoverHandler {
            property point last: Qt.point(-1, -1)
            onPointChanged: {
                const p = point.scenePosition
                if (Math.abs(p.x - last.x) < 1 && Math.abs(p.y - last.y) < 1) return
                last = p
                win.activity()
            }
        }
    }
}
