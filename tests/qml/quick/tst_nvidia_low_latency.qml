import QtQuick
import QtQuick.Layouts
import QtTest
import Veyra
import VeyraTest 1.0
Item {
    id: fixture
    width: 640; height: 300
    QtObject {
        id: bridge
        property bool nvidiaLowLatencyAvailable: true
        property int nvidiaLowLatency: 0
        property int latencyProfile: 0
        property bool running: false
        property string presentationStatus: ""
    }
    ColumnLayout {
        width: parent.width
        NvidiaLowLatencyEditor { id: list; backend: bridge; namePrefix: "test-list" }
        NvidiaLowLatencyEditor { id: node; backend: bridge; namePrefix: "test-node" }
    }
    TestCase {
        name: "NvidiaLowLatencyModes"
        when: windowShown
        function init(){bridge.nvidiaLowLatencyAvailable=true;bridge.nvidiaLowLatency=0;bridge.latencyProfile=0;bridge.running=false;wait(20)}
        function choice(editor){return findChild(editor,editor.namePrefix+"-nvidia-low-latency")}
        function profileChoice(editor){return findChild(editor,editor.namePrefix+"-latency-profile")}
        function test_off_on_and_boost(){
            for(const editor of [list,node]){
                const control=choice(editor)
                compare(control.options.length,3)
                compare(control.options[0].id,"0");compare(control.options[0].label,"关")
                compare(control.options[1].id,"1");compare(control.options[1].label,"开")
                compare(control.options[2].id,"2");compare(control.options[2].label,"开+增强")
                compare(control.current,"0")
                compare(findChild(editor,editor.namePrefix+"-nvidia-low-latency-row").hint,"")
                const prof=profileChoice(editor)
                compare(prof.options.length,3)
                compare(prof.options[0].id,"0");compare(prof.options[1].id,"1");compare(prof.options[2].id,"2")
                compare(prof.current,"0")
            }
            compare(bridge.nvidiaLowLatency,0,"creation does not enable low latency")
            compare(bridge.latencyProfile,0,"creation defaults to balanced low latency")
        }
        function test_clicks_and_shared_value(){
            const a=choice(list),b=choice(node)
            const on=a.currentItem.parent.children[1]
            mouseClick(on)
            compare(bridge.nvidiaLowLatency,1);compare(a.current,"1");compare(b.current,"1")
            const boost=a.currentItem.parent.children[2]
            mouseClick(boost)
            compare(bridge.nvidiaLowLatency,2);compare(a.current,"2");compare(b.current,"2")
            const off=b.currentItem.parent.children[0]
            mouseClick(off)
            compare(bridge.nvidiaLowLatency,0);compare(a.current,"0");compare(b.current,"0")
            const pa=profileChoice(list),pb=profileChoice(node)
            mouseClick(pa.currentItem.parent.children[1])
            compare(bridge.latencyProfile,1);compare(pa.current,"1");compare(pb.current,"1")
            mouseClick(pb.currentItem.parent.children[2])
            compare(bridge.latencyProfile,2);compare(pa.current,"2");compare(pb.current,"2")
        }
        function test_boost_and_out_of_range_clamping(){
            bridge.nvidiaLowLatency=2
            for(const editor of [list,node]){compare(choice(editor).current,"2");compare(choice(editor).currentIndex,2)}
            bridge.nvidiaLowLatency=5
            for(const editor of [list,node]){compare(choice(editor).current,"2");compare(choice(editor).currentIndex,2)}
        }
        function test_unavailable_keeps_choice_disabled(){
            bridge.nvidiaLowLatency=1;bridge.nvidiaLowLatencyAvailable=false
            for(const editor of [list,node]){
                compare(choice(editor).enabled,false);compare(choice(editor).current,"0")
                compare(findChild(editor,editor.namePrefix+"-nvidia-low-latency-row").hint,"需要 NVIDIA 显卡")
            }
            compare(bridge.nvidiaLowLatency,1,"hardware visibility does not rewrite the retained setting")
        }
    }
}
