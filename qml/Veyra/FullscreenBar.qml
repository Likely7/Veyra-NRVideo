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
    signal requestMousePassthrough()
    property bool mousePassthrough: false
    property bool mousePassthroughAvailable: false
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
        else if (active && editing) bar.focusEditor()
        else if (active && !interacting) Qt.callLater(function() {
            if (win.active && !win.interacting) owner.requestActivate()
        })
    }
    onEditingChanged: {
        if (editing) {
            win.requestActivate()
            Qt.callLater(function() { if (win.editing) bar.focusEditor() })
        }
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
    visible: !mousePassthrough && (shown || fade > 0.01)
    onVisibleChanged: {
        if (visible) syncWindowMask()
        veyra.logUi("ui-fullscreen", "control window visible=" + visible)
    }

    // Keep the native input/render mask tightly rounded around the pill so corners
    // never show dark outer triangles in GPU mode or window capture, while adding
    // headroom strictly above y=menuRoom for hover tips, thumbnail peeks, and menus.
    readonly property int tipRoom: 52
    readonly property rect barMaskRect: Qt.rect(0, menuRoom, width, barHeight)
    readonly property rect extraMaskRect: menuOpen ? Qt.rect(0, 0, width, menuRoom)
                                        : bar.seekPreviewOpen ? Qt.rect(0, menuRoom - 128, width, 128)
                                        : bar.hovered ? Qt.rect(0, menuRoom - tipRoom, width, tipRoom)
                                        : Qt.rect(0, 0, 0, 0)
    function syncWindowMask() {
        veyra.setWindowMask(win, barMaskRect, bar.radius, extraMaskRect)
    }
    onBarMaskRectChanged: syncWindowMask()
    onExtraMaskRectChanged: syncWindowMask()
    Component.onCompleted: syncWindowMask()

    CineBar {
        id: bar
        x: 0
        y: win.menuRoom
        width: win.width
        height: win.barHeight
        onRadiusChanged: win.syncWindowMask()
        fullscreen: !win.cinema
        mousePassthroughAvailable: win.mousePassthroughAvailable
        onRequestMousePassthrough: win.requestMousePassthrough()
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
