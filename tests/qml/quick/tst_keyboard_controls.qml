import QtQuick
import QtTest
import Veyra

// Field audit 2026-11-26: the shared controls could not be reached or used
// with the keyboard, a held click was dropped, and window shortcuts fired
// through a focused control.
Item {
    id: root
    width: 520; height: 360
    property int clicks: 0
    property int windowSpace: 0
    property bool on: false
    property string picked: "a"
    Shortcut { sequence: "Space"; onActivated: root.windowSpace++ }
    VButton { id: button; x: 10; y: 10; text: "Go"; onClicked: root.clicks++ }
    VSwitch { id: sw; x: 120; y: 14; checked: root.on; onToggled: checked => root.on = checked }
    VSeg {
        id: seg; x: 10; y: 60
        options: [{id:"a",label:"A"},{id:"b",label:"B",disabled:true},{id:"c",label:"C"}]
        current: root.picked
        onPicked: id => root.picked = id
    }
    property string chosen: "1"
    VSelect {
        id: select; x: 260; y: 60; width: 150
        options: [{id:"1",label:"One"},{id:"2",label:"Two"}]
        value: options.find(o => o.id === root.chosen).label
        onPicked: id => root.chosen = id
    }
    property int confirmed: 0
    // A button that derives from VButton: one key press, one click.
    ControllerPanelButton { id: derived; x: 10; y: 200; text: "Panel"; onClicked: root.clicks++ }
    VConfirm { id: confirmBox; objectName: "kb-confirm" }
    TestCase {
        name: "KeyboardControls"
        when: windowShown
        function init() { root.clicks = 0; root.windowSpace = 0; root.on = false; root.picked = "a" }
        function test_held_click_still_counts() {
            mousePress(button)
            wait(1200)
            mouseRelease(button)
            compare(root.clicks, 1)
        }
        function test_button_space_and_enter() {
            button.forceActiveFocus()
            verify(button.activeFocus)
            keyClick(Qt.Key_Space)
            keyClick(Qt.Key_Return)
            compare(root.clicks, 2)
            compare(root.windowSpace, 0, "a focused button owns Space")
        }
        function test_derived_button_acts_once() {
            derived.forceActiveFocus()
            keyClick(Qt.Key_Space)
            compare(root.clicks, 1)
            keyClick(Qt.Key_Return)
            compare(root.clicks, 2)
        }
        function test_tab_moves_between_controls() {
            button.forceActiveFocus()
            keyClick(Qt.Key_Tab)
            verify(sw.activeFocus)
            keyClick(Qt.Key_Space)
            verify(root.on)
        }
        function test_segment_arrows_skip_disabled() {
            seg.forceActiveFocus()
            keyClick(Qt.Key_Right)
            compare(root.picked, "c")
            keyClick(Qt.Key_Left)
            compare(root.picked, "a")
        }
        function test_confirm_keyboard() {
            root.confirmed = 0
            button.forceActiveFocus()
            confirmBox.askRemove("X", "", () => root.confirmed++)
            wait(300)
            keyClick(Qt.Key_Return)
            verify(confirmBox.shown, "a stray Enter must not confirm")
            keyClick(Qt.Key_Tab)          // to cancel
            keyClick(Qt.Key_Tab)          // to delete
            keyClick(Qt.Key_Return)
            compare(root.confirmed, 1)
            verify(!confirmBox.shown)
            verify(button.activeFocus, "focus goes back to where it was")
        }
        function test_confirm_tab_stays_inside() {
            button.forceActiveFocus()
            confirmBox.askRemove("X", "", () => {})
            wait(300)
            const inside = item => { for (let p = item; p; p = p.parent) if (p === confirmBox) return true; return false }
            for (let i = 0; i < 5; ++i) {
                keyClick(Qt.Key_Tab)
                verify(inside(confirmBox.Window.activeFocusItem), "Tab " + (i + 1) + " left the confirmation")
            }
            keyClick(Qt.Key_Backtab)
            verify(inside(confirmBox.Window.activeFocusItem), "Shift+Tab left the confirmation")
            keyClick(Qt.Key_Escape)
            verify(!confirmBox.shown, "Esc still cancels after tabbing")
            verify(button.activeFocus, "focus goes back to where it was")
        }
        function test_select_keyboard_pick_keeps_focus() {
            root.chosen = "1"
            select.forceActiveFocus()
            keyClick(Qt.Key_Space)
            wait(300)
            keyClick(Qt.Key_Down)
            keyClick(Qt.Key_Down)
            keyClick(Qt.Key_Return)
            tryCompare(root, "chosen", "2", 1000)
            tryVerify(() => select.activeFocus, 1000, "focus returns to the select after its menu closes")
        }
        function test_accessible_names() {
            compare(button.Accessible.name, "Go")
            compare(button.Accessible.role, Accessible.Button)
            compare(sw.Accessible.role, Accessible.CheckBox)
        }
    }
}
