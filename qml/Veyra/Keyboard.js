// Keyboard and focus helpers shared by the V* controls, dialogs and Main.qml.
// Attached properties (Item.Window) are read by the callers: a .pragma library
// script has no QML imports to resolve them.
.pragma library

// Space or Enter presses a focused button, switch or header.
function isActivateKey(event) {
    return event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter
}

// Keys.onPressed for a control: run `action` on Space/Enter (once per press, not
// on auto-repeat) and accept the event so it goes no further.
function activate(event, action) {
    if (!isActivateKey(event)) return false
    event.accepted = true
    if (!event.isAutoRepeat) action()
    return true
}

// A text field: its keys belong to editing (cursor, selection, typing).
function isTextInput(item) {
    return !!item && "cursorPosition" in item && "editingFinished" in item
}

// The label of the VRow a control sits in, for Accessible.name.
function rowLabel(item) {
    for (let p = item ? item.parent : null; p; p = p.parent)
        if (p.isRow === true) return p.label
    return ""
}

// Whether `focusItem` (the window's active focus item) is `root` or inside it.
function contains(root, focusItem) {
    for (let item = focusItem; item; item = item.parent)
        if (item === root) return true
    return false
}

// The next control in the window's Tab order, walking from `from`, that lies
// inside `root`. The order wraps, so the walk comes back round to root's own
// controls; the bound only guards against a malformed chain.
function nextInside(root, from, forward) {
    for (let item = from, i = 0; item && i < 2000; ++i) {
        item = item.nextItemInFocusChain(forward)
        if (!item || item === from) return null
        if (item !== root && contains(root, item)) return item
    }
    return null
}
// Moves focus to that control, as Tab or Shift+Tab would.
function focusNextInside(root, from, forward) {
    const next = nextInside(root, from, forward)
    if (next) next.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
}

// Open Tab traps (TabTrap), newest last. Only the topmost one, such as a
// confirmation over a dialog, keeps Tab inside it; the one underneath waits.
const trapStack = []
function setTrapActive(root, active) {
    const i = trapStack.indexOf(root)
    if (i >= 0) trapStack.splice(i, 1)
    if (active && root) trapStack.push(root)
}
function isTopTrap(root) { return trapStack[trapStack.length - 1] === root }

// Give focus back to `previous` when it can still take it, else to `fallback`
// (the window's content item).
function restoreFocus(previous, fallback) {
    if (previous && previous.visible && previous.enabled) previous.forceActiveFocus()
    else if (fallback) fallback.forceActiveFocus()
}
