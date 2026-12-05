// .pop / .opt — the design's popover menu (core.js app.menu, app.css .pop).
//
// Items: [{ label, note, icon, checked, disabled, danger, gold, tag, sep, head }] like the design's
// list; `picked(index, item)` fires 130 ms after the click, once the check has moved,
// and the menu closes (core.js: setTimeout(() => { closeMenu(); onPick(o) }, 130)).
// Opening (M14): opacity .15s, scale .9 -> 1 and translate 0 8px -> 0 over .45s
// --spring, from the anchor's centre on the edge nearest the anchor.
// The check (M15): opacity .15s, scale .4 -> 1 over .4s --spring.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

Popup {
    id: pop
    property string title: ""
    property var items: []
    property Item anchorItem: null
    property string placement: "up"
    property bool above: false
    // Optional local-window bottom boundary for upward menus. The fullscreen
    // cinema bar uses this to keep a popover clear of the 92px playback pill.
    property real aboveLimit: -1
    readonly property real menuAvailableWidth: Math.max(1, (parent ? parent.width : 640) - 16)
    readonly property real measuredWidth: {
        let widest = titleMetrics.advanceWidth(title) + 44
        for (const o of items) {
            const extra = 52 + (o.icon ? 28 : 0) + (o.tag ? labelMetrics.advanceWidth(o.tag) + 30 : 0)
            widest = Math.max(widest, labelMetrics.advanceWidth(o.label || o.head || "") + extra)
        }
        return widest
    }
    width: Math.min(menuAvailableWidth, Math.max(220, anchorItem ? anchorItem.width : 0, Math.min(720, measuredWidth)))
    FontMetrics { id: labelMetrics; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.Medium }
    FontMetrics { id: titleMetrics; font.family: Theme.fontUi; font.pixelSize: 11; font.weight: Font.Medium }
    signal picked(int index, var item)

    // The design's local copy of the checked flags, so the tick moves on click
    // before the owner's model catches up.
    property var checks: []
    onItemsChanged: checks = items.map(o => o.checked === true)

    function positionAtAnchor() {
        if (!anchorItem) return
        const win = anchorItem.Window.contentItem
        // The window can be gone while a queued placement still runs; without this
        // the next line throws "Cannot read property 'width' of null".
        if (!win) return
        const r = anchorItem.mapToItem(win, 0, 0)
        const ph = height
        const pw = width
        // "at": a context menu whose top-left corner sits at the pointer (the
        // anchor is a 1px item moved there), flipped to stay inside the window.
        if (placement === "at") {
            const ax = r.x + 2 + pw > win.width - 8 ? r.x - pw - 2 : r.x + 2
            const ay = r.y + 2 + ph > win.height - 8 ? r.y - ph - 2 : r.y + 2
            const cx = Math.max(8, Math.min(ax, win.width - pw - 8)), cy = Math.max(8, Math.min(ay, win.height - ph - 8))
            above = cy < r.y
            originX = r.x - cx
            const q = parent.mapFromItem(win, cx, cy)
            x = q.x; y = q.y
            return
        }
        let px = Math.max(8, Math.min(r.x + anchorItem.width / 2 - pw / 2, win.width - pw - 8))
        let py = placement === "down" ? r.y + anchorItem.height + 8 : r.y - ph - 8
        if (placement !== "down" && aboveLimit >= 0)
            py = Math.min(py, aboveLimit - ph)
        if (py < 8)
            py = placement !== "down" && aboveLimit >= 0 ? 8 : r.y + anchorItem.height + 8
        if (py + ph > win.height - 8) py = Math.max(8, r.y - ph - 8)
        above = py < r.y
        originX = r.x + anchorItem.width / 2 - px
        const p = parent.mapFromItem(win, px, py)
        x = p.x; y = p.y
    }
    // place: "up" (the design's default), "down" (selects) or "at" (context
    // menus, at the pointer).
    function openAt(anchor, place) {
        anchorItem = anchor
        placement = place
        checks = items.map(o => o.checked === true)
        // Finish the nested row/column layouts before the approved spring
        // starts. Otherwise the first option moves when the title's implicit
        // height arrives on the first render (14 -> 42 in the regression).
        contentItem.width = width - leftPadding - rightPadding
        contentItem.ensurePolished()
        col.ensurePolished()
        positionAtAnchor()
        open()
    }
    onHeightChanged: if (visible && anchorItem) positionAtAnchor()
    onWidthChanged: if (visible && anchorItem) positionAtAnchor()
    Connections {
        target: pop.parent
        function onWidthChanged() { if (pop.visible) Qt.callLater(pop.positionAtAnchor) }
        function onHeightChanged() { if (pop.visible) Qt.callLater(pop.positionAtAnchor) }
    }
    Connections {
        target: pop.anchorItem
        function onXChanged() { if (pop.visible) Qt.callLater(pop.positionAtAnchor) }
        function onYChanged() { if (pop.visible) Qt.callLater(pop.positionAtAnchor) }
    }
    property real originX: width / 2
    // For the motion probe.
    readonly property real motionScale: motion.s
    // Software drawing (the default since 2.1.1) puts every glyph on a whole
    // pixel, and a label left of its place by any fraction lands a full pixel
    // left. The spring's tail swings scale and lift past their end values and
    // back (1.043, 0.99 and 1.001 of the way at 24%, 44% and 61%), under half
    // a pixel on a normal menu, so each opening moved every label 1 px
    // sideways and back twice (screen recordings, 2026-11-06). With software
    // drawing the opening therefore stops where the spring first reaches its
    // end; GPU drawing still draws the whole spring.
    property bool holdLanding: (typeof vySoftwareUi !== "undefined" && vySoftwareUi)
        || contentItem.GraphicsInfo.api === GraphicsInfo.Software
    onAboutToShow: { motion.opening = true; motion.landed = false; keyIndex = -1 }
    // Keyboard: Up/Down move a highlight over the enabled options, Enter or Space
    // picks it (as a click would); Esc closes through closePolicy.
    property int keyIndex: -1
    function stepKey(direction) {
        const n = items.length
        let i = keyIndex < 0 ? (direction > 0 ? -1 : n) : keyIndex
        for (let k = 0; k < n; ++k) {
            i = (i + direction + n) % n
            const o = items[i]
            if (o && !o.sep && !o.head && !o.disabled) { keyIndex = i; return }
        }
    }
    // A click or Enter on option `i`: tick it, then report it after the tick shows.
    function pick(i) {
        checks = items.map((o, k) => k === i)
        pickTimer.index = i
        pickTimer.restart()
    }
    function pickKey() { if (keyIndex >= 0 && keyIndex < items.length) pick(keyIndex) }
    onAboutToHide: { motion.opening = false; motion.landed = false }

    parent: Overlay.overlay
    padding: 0
    modal: false
    // Takes focus so Esc closes it (CloseOnEscape needs the popup focused).
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    implicitHeight: Math.min(420, Math.max(1, (parent ? parent.height : 640) - 16), col.implicitHeight + 12)
    background: null

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.d(150) }
            NumberAnimation { target: motion; property: "s"; from: 0.9; to: 1; duration: Theme.d(450); easing.bezierCurve: Theme.spring }
            NumberAnimation { target: motion; property: "dy"; from: 8; to: 0; duration: Theme.d(450); easing.bezierCurve: Theme.spring }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0; duration: Theme.d(150) }
            NumberAnimation { target: motion; property: "s"; to: 0.9; duration: Theme.d(450); easing.bezierCurve: Theme.spring }
            NumberAnimation { target: motion; property: "dy"; to: 8; duration: Theme.d(450); easing.bezierCurve: Theme.spring }
        }
    }
    QtObject {
        id: motion
        property real s: 1
        property real dy: 0
        // Set once the opening spring first reaches 1; holdLanding keeps it there.
        property bool opening: false
        property bool landed: false
        onSChanged: if (opening && s >= 1) landed = true
        readonly property bool held: landed && pop.holdLanding
    }

    // Popup itself is not an Item, so one content item carries the shadow, the panel
    // and the list, and the scale/translate motion with them.
    contentItem: Item {
        // Cut out of the native video window (main.cpp syncVideoCovers).
        objectName: "videoCover"
        property real coverRadius: 14
        focus: true
        Keys.onUpPressed: pop.stepKey(-1)
        Keys.onDownPressed: pop.stepKey(1)
        Keys.onReturnPressed: pop.pickKey()
        Keys.onEnterPressed: pop.pickKey()
        Keys.onSpacePressed: pop.pickKey()
        Keys.onShortcutOverride: event => {
            if ([Qt.Key_Up, Qt.Key_Down, Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].indexOf(event.key) >= 0) event.accepted = true
        }
        Accessible.role: Accessible.PopupMenu
        Accessible.name: pop.title
        transform: [
            Scale {
                origin.x: pop.originX
                origin.y: pop.above ? pop.height : 0
                xScale: motion.held ? 1 : motion.s
                yScale: motion.held ? 1 : motion.s
            },
            Translate { y: motion.held ? 0 : motion.dy }
        ]
        Loader {
            active: !(typeof vySoftwareUi !== "undefined" && vySoftwareUi)
            anchors.fill: parent
            sourceComponent: Item {
                Rectangle {
                    id: shadowSrc
                    anchors.fill: parent
                    anchors.margins: 12
                    radius: 14
                    color: "black"
                    visible: false
                }
                MultiEffect {
                    source: shadowSrc
                    anchors.fill: shadowSrc
                    shadowEnabled: true
                    shadowColor: Qt.rgba(0, 0, 0, 0.8)
                    shadowBlur: 1.0
                    blurMax: 50
                    shadowVerticalOffset: 24
                    autoPaddingEnabled: true
                }
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: 14
            color: Theme.popover
            border.width: 1
            border.color: Theme.stroke2
        }
        Flickable {
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            contentHeight: col.implicitHeight
            implicitHeight: col.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: VScrollBar { }
            ColumnLayout {
                id: col
                width: parent.width
                spacing: 0
                // .pop h6
                Text {
                    visible: pop.title.length > 0
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    Layout.margins: 6
                    Layout.leftMargin: 10
                    text: pop.title
                    color: Theme.t3
                    font.family: Theme.fontUi
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    font.letterSpacing: 0.44
                }
                Repeater {
                    model: pop.items
                    delegate: Loader {
                        id: row
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        sourceComponent: modelData.sep ? sepC : modelData.head ? headC : optC
                        Component {
                            id: sepC
                            Item {
                                implicitHeight: 9
                                Rectangle { x: 6; width: parent.width - 12; y: 4; height: 1; color: Theme.stroke }
                            }
                        }
                        Component {
                            id: headC
                            Text {
                                topPadding: 6; bottomPadding: 6; leftPadding: 10
                                text: row.modelData.head
                                color: Theme.t3
                                font.family: Theme.fontUi
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                wrapMode: Text.Wrap
                            }
                        }
                        Component {
                            id: optC
                            // .opt: padding 8px 10px, radius 9, hover rgba(255,255,255,.06).
                            Rectangle {
                                implicitHeight: optRow.implicitHeight + 16
                                radius: 9
                                opacity: row.modelData.disabled ? 0.4 : 1
                                color: (optHover.hovered || pop.keyIndex === row.index) && !row.modelData.disabled ? Theme.tint(0.06) : "transparent"
                                border.width: pop.keyIndex === row.index ? 1 : 0
                                border.color: Theme.accent
                                Accessible.role: Accessible.MenuItem
                                Accessible.name: row.modelData.label
                                Accessible.checkable: true
                                Accessible.checked: pop.checks[row.index] === true
                                RowLayout {
                                    id: optRow
                                    anchors.left: parent.left; anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.leftMargin: 10; anchors.rightMargin: 10
                                    spacing: 10
                                    VIcon { visible: !!row.modelData.icon; name: row.modelData.icon || ""; color: Theme.t1 }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        spacing: 3
                                        Text {
                                            objectName: "vmenu-option-label"
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            text: row.modelData.label
                                            color: row.modelData.danger === true ? Theme.err
                                                   : row.modelData.gold === true ? Theme.warn : Theme.t1
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.fsBody
                                            font.weight: Font.Medium
                                            wrapMode: Text.Wrap
                                        }
                                        Text {
                                            visible: !!row.modelData.note
                                            Layout.fillWidth: true
                                            text: row.modelData.note || ""
                                            color: Theme.t3
                                            font.family: Theme.fontUi
                                            font.pixelSize: 11
                                            wrapMode: Text.Wrap
                                        }
                                    }
                                    VTag { visible: !!row.modelData.tag; text: row.modelData.tag || ""; kind: row.modelData.tagKind || "" }
                                    // .chk: margin-left auto, accent, .4 -> 1 on the spring.
                                    VIcon {
                                        name: "check"
                                        color: Theme.accent
                                        readonly property bool on: pop.checks[row.index] === true
                                        opacity: on ? 1 : 0
                                        scale: on ? 1 : 0.4
                                        Behavior on opacity { NumberAnimation { duration: Theme.d(150) } }
                                        Behavior on scale { NumberAnimation { duration: Theme.d(400); easing.bezierCurve: Theme.spring } }
                                    }
                                }
                                HoverHandler { id: optHover; enabled: !row.modelData.disabled; cursorShape: Qt.PointingHandCursor }
                                TapHandler {
                                    enabled: !row.modelData.disabled
                                    gesturePolicy: TapHandler.WithinBounds
                                    longPressThreshold: 0
                                    onTapped: pop.pick(row.index)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Timer {
        id: pickTimer
        property int index: -1
        interval: 130
        onTriggered: { const it = pop.items[index] || {}; if (typeof veyra !== "undefined") veyra.logUi("ui-menu", (pop.title || pop.objectName || "menu") + " pick " + index + " " + (it.act || it.id || it.label || "")); pop.close(); pop.picked(index, pop.items[index]) }
    }
}
