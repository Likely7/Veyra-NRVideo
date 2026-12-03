import QtQuick
import QtTest
import Veyra

Item {
    id: host
    width: 760
    height: 420
    property string dialog: "fixture"
    property string choice: ""
    property real motionScale: 1
    function close() { host.dialog = "" }

    // A page control under the scrim: Tab must not reach it while the dialog is up.
    VButton { id: behind; x: 4; y: 4; text: "Behind" }

    DialogLayer {
        id: dialog
        dialogHost: host
        key: "fixture"
        title: "Connection settings"
        sub: "Choose the capture source and input format before connecting."
        dialogWidth: 760
        foot: "Close any other application using this capture device."
        actions: [
            { label: "Cancel" },
            { label: "Apply settings and reconnect", primary: true, icon: "play" }
        ]
        onActionTriggered: label => host.choice = label
        DialogTextField { implicitWidth: 485; text: "192.168.1.1" }
        VButton { id: forget; text: "Forget"; onClicked: confirm.askRemove("host", "", () => {}) }
        Item { implicitHeight: 510 }
    }

    // DialogHost's shared confirmation sits beside the dialogs, over them.
    VConfirm { id: confirm; objectName: "fixture-confirm"; z: 10 }

    TestCase {
        name: "DialogLayout"
        when: windowShown
        // Whether the window's focus is `root` or a control inside it.
        function focusIn(root) { for (let p = root.Window.activeFocusItem; p; p = p.parent) if (p === root) return true; return false }

        function test_controls_inside_window_data() {
            return [
                { tag: "normal", width: 760, height: 420, horizontalScroll: false },
                { tag: "short", width: 720, height: 260, horizontalScroll: false },
                { tag: "portrait", width: 360, height: 330, horizontalScroll: true }
            ]
        }

        function test_controls_inside_window(data) {
            host.width = data.width
            host.height = data.height
            host.dialog = ""
            host.choice = ""
            host.dialog = "fixture"
            tryCompare(dialog, "motionS", 1)
            compare(dialog.width, Math.min(dialog.dialogWidth, data.width - 24))
            verify(dialog.bodyViewport.height > 38)
            compare(dialog.bodyViewport.contentWidth > dialog.bodyViewport.width, data.horizontalScroll)
            const action = dialog.primaryAction
            verify(action && action.visible)
            const location = action.mapToItem(host, 0, 0)
            verify(location.x >= 0 && location.y >= 0)
            verify(location.x + action.width <= host.width)
            verify(location.y + action.height <= host.height)
            mouseClick(action)
            compare(host.choice, "Apply settings and reconnect")
        }

        // Field run 2026-11-27: one Tab after opening the PC dialog left it, so
        // no focus ring showed and Esc stopped closing it.
        function test_tab_stays_inside_open_dialog() {
            host.width = 760
            host.height = 420
            host.dialog = ""
            host.dialog = "fixture"
            tryVerify(() => focusIn(dialog), 1000, "the dialog takes focus when it opens")
            for (let i = 0; i < 6; ++i) {
                keyClick(Qt.Key_Tab)
                verify(!behind.activeFocus, "Tab " + (i + 1) + " reached the page behind the dialog")
                verify(focusIn(dialog), "Tab " + (i + 1) + " left the dialog")
            }
            keyClick(Qt.Key_Backtab)
            verify(focusIn(dialog), "Shift+Tab left the dialog")
            keyClick(Qt.Key_Escape)
            compare(host.dialog, "", "Esc still closes the dialog after tabbing")
        }

        // Field run 2026-11-27: with a confirmation over the PC dialog, both kept
        // pulling Tab focus back and it ended under the confirmation's scrim.
        function test_tab_stays_in_confirmation_over_dialog() {
            host.width = 760
            host.height = 420
            host.dialog = ""
            host.dialog = "fixture"
            tryVerify(() => dialog.activeFocus, 1000)
            forget.forceActiveFocus()
            keyClick(Qt.Key_Space)
            verify(confirm.shown)
            for (let i = 0; i < 5; ++i) {
                keyClick(Qt.Key_Tab)
                verify(focusIn(confirm), "Tab " + (i + 1) + " left the confirmation")
            }
            keyClick(Qt.Key_Escape)
            verify(!confirm.shown, "Esc cancels the confirmation")
            compare(host.dialog, "fixture", "and leaves the dialog open")
            verify(forget.activeFocus, "focus goes back to the button that asked")
            keyClick(Qt.Key_Escape)
            compare(host.dialog, "")
        }
    }
}
