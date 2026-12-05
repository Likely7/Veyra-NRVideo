import QtQuick
import QtQuick.Layouts
import QtTest
import Veyra

Item {
    id: fixture
    width: 420;height: 400
    QtObject { id: fakeBridge; property int contentRate: 0 }
    ColumnLayout {
        anchors.left: parent.left;anchors.right: parent.right
        DedupModeRow { id: list; backend: fakeBridge; namePrefix: "fixture-list" }
        DedupModeRow { id: node; backend: fakeBridge; namePrefix: "fixture-node"; showHelp: false }
    }
    TestCase {
        name: "DedupModes"
        when: windowShown
        function init() { fakeBridge.contentRate=0;list.lastMode=1;node.lastMode=1;fixture.width=420;wait(30) }
        function selectRow(prefix) { return findChild(fixture,"fixture-"+prefix+"-content-rate") }
        function toggle(prefix) { mouseClick(findChild(fixture,"fixture-"+prefix+"-dedup-enabled")) }
        function test_three_modes_are_offered() {
            for(const editor of [list,node]) {
                compare(editor.label,"Detect 30 fps Console Games (Deduplicate)")
                compare(editor.modes.length,3)
                compare(editor.modes[0].id,"6");compare(editor.modes[0].label,"Fixed 60→30 (Best for 30 fps Consoles)")
                compare(editor.modes[1].id,"5");compare(editor.modes[1].label,"60→30 (Smart compat)")
                compare(editor.modes[2].id,"1");compare(editor.modes[2].label,"Auto-Detect Frame Rate")
            }
        }
        function test_default_stays_off_until_enabled() {
            compare(fakeBridge.contentRate,0)
            compare(selectRow("list").enabled,false)
            toggle("list")
            compare(fakeBridge.contentRate,1)
            compare(selectRow("node").enabled,true)
        }
        function test_sparse_mode_id_and_external_updates() {
            fakeBridge.contentRate=1
            selectRow("list").picked("5")
            compare(fakeBridge.contentRate,5)
            compare(selectRow("list").value,"60→30 (Smart compat)")
            compare(selectRow("node").value,"60→30 (Smart compat)")
            selectRow("node").picked("6")
            compare(fakeBridge.contentRate,6)
            compare(selectRow("list").value,"Fixed 60→30 (Best for 30 fps Consoles)")
            compare(selectRow("node").value,"Fixed 60→30 (Best for 30 fps Consoles)")
            fakeBridge.contentRate=1
            compare(selectRow("list").value,"Auto-Detect Frame Rate")
            selectRow("list").picked("3")
            compare(fakeBridge.contentRate,1)
        }
        function test_turning_off_and_on_keeps_the_chosen_mode() {
            for(const mode of [5,6]) {
                fakeBridge.contentRate=mode
                toggle("list");compare(fakeBridge.contentRate,0)
                compare(selectRow("node").enabled,false)
                toggle("node");compare(fakeBridge.contentRate,mode)
            }
        }
        function test_legacy_label_and_narrow_layout() {
            for(const legacy of [2,3,4]){
                fakeBridge.contentRate=legacy
                compare(selectRow("list").value,"Auto-Detect Frame Rate")
            }
            fixture.width=240
            fakeBridge.contentRate=5
            wait(50)
            const control=selectRow("node"),point=control.mapToItem(node,0,0)
            verify(point.x>=0&&point.x+control.width<=node.width+1)
        }
    }
}
