// Keeps Tab and Shift+Tab inside the parent (a dialog, a confirmation) while
// `active`. Qt walks the whole window's Tab order, and a focused button moves
// focus itself before its dialog sees the key, so focus would otherwise land
// on page controls hidden under the scrim, where Esc no longer reaches the
// dialog. When Tab carries focus out, this puts it on the parent's next
// control instead, wrapping round. With several open (a confirmation over a
// dialog) only the newest acts.
import QtQuick
import "Keyboard.js" as K

Item {
    id: trap
    property bool active: false
    // Kept for teardown: parent may already be gone by then.
    property Item owner: null
    // The control inside that last had focus. Cleared when focus first goes
    // anywhere else (a confirmation opened on top), so that move is left alone.
    property Item lastInside: null
    onActiveChanged: {
        lastInside = null
        K.setTrapActive(owner, active)
    }
    Component.onCompleted: {
        owner = parent
        K.setTrapActive(owner, active)
    }
    Component.onDestruction: K.setTrapActive(owner, false)
    Connections {
        target: trap.active && trap.owner ? trap.owner.Window.window : null
        function onActiveFocusItemChanged() {
            const root = trap.owner, item = root.Window.activeFocusItem, from = trap.lastInside
            trap.lastInside = item && K.contains(root, item) ? item : null
            if (!item || trap.lastInside) return
            // Only a Tab move: it lands on a Tab stop next to the control that had
            // focus. Code giving focus elsewhere (a menu, a page) is left alone.
            if (!from || item.activeFocusOnTab !== true || !K.isTopTrap(root)) return
            K.focusNextInside(root, from, from.nextItemInFocusChain(false) !== item)
        }
    }
}
