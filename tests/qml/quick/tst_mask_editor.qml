import QtQuick
import QtTest
import Veyra

Item {
    id: fixture
    width: 420; height: 440
    QtObject {
        id: backend
        property var protectionState: ({enabled:true,feather:2,regions:[],drawShape:""})
        property var exclusionState: ({enabled:true,feather:12,regions:[],drawShape:""})
        property var preferences: ({})
        property bool exclusionOverlayVisible: false
        property int hudProtect: 0
        property bool hudAllEffects: false
        property bool hudLock: false
        property bool dynamicHud: false
        property bool subtitleHold: false
        property bool fgAntiFlicker: false
        property string fgBackendName: "vfg"
        property var edits: []
        function patch(all, fields) {
            if(all) exclusionState=Object.assign({},exclusionState,fields)
            else protectionState=Object.assign({},protectionState,fields)
        }
        function beginMaskDraw(all,shape) {
            patch(!all,{drawShape:""});patch(all,{drawShape:shape})
            edits=edits.concat([{all:all,shape:shape}])
        }
        function setMaskFeather(all,value) { patch(all,{feather:value}) }
        function selectExclusionRegion(index) { exclusionOverlayVisible=true;patch(true,{selected:index}) }
        function clearMaskRegions(all) { patch(all,{regions:[]}) }
        function removeMaskRegion(all,index) {
            const state=all?exclusionState:protectionState
            patch(all,{regions:state.regions.filter(region=>region.index!==index)})
        }
    }
    MaskEditor {
        id: editor
        bridge: backend
        width: fixture.width-32
        anchors.left: parent.left; anchors.leftMargin: 16
        namePrefix: "fixture-mask"
    }
    Component {
        id: protectionControl
        HudProtectControl { width: 300; instantExpansion: true; bridge: backend; objectName: "fixture-hud" }
    }
    TestCase {
        name: "MaskEditor"
        when: windowShown
        function init() {
            fixture.width=420;editor.hud=false;backend.edits=[];backend.hudProtect=0
            backend.exclusionOverlayVisible=false
            backend.protectionState={enabled:true,feather:2,regions:[],drawShape:""}
            backend.exclusionState={enabled:true,feather:12,regions:[],drawShape:""}
            wait(30)
        }
        function test_draw_routes_to_the_selected_mask() {
            for(const all of [false,true]) {
                editor.hud=all
                const button=findChild(editor,"fixture-mask-draw-ellipse")
                mouseClick(button)
                compare(backend.edits[backend.edits.length-1].all,all)
                compare(editor.drawShape,"ellipse")
                mouseClick(button)
                compare(editor.drawShape,"")
                mouseClick(findChild(editor,"fixture-mask-draw-rect"))
                compare(editor.drawShape,"rect")
            }
        }
        function test_feather_does_not_lose_model_binding() {
            const slider=findChild(editor,"fixture-mask-feather")
            compare(slider.value,2)
            slider.commitValue(29)
            compare(backend.protectionState.feather,29)
            backend.patch(false,{feather:7})
            compare(slider.value,7)
            editor.hud=true
            compare(slider.value,12)
            slider.commitValue(41)
            compare(backend.exclusionState.feather,41)
            compare(backend.protectionState.feather,7)
        }
        function test_delete_uses_the_storage_index() {
            editor.hud=true
            backend.patch(true,{regions:[{index:3,left:.1,top:.2,right:.5,bottom:.6,ellipse:true}]})
            wait(30)
            const button=findChild(editor,"fixture-mask-remove-0")
            verify(button)
            mouseClick(button)
            compare(backend.exclusionState.regions.length,0)
        }
        function test_narrow_editor_buttons_remain_reachable() {
            fixture.width=320;wait(30)
            for(const name of ["rect","ellipse"]) {
                const button=findChild(editor,"fixture-mask-draw-"+name)
                const point=button.mapToItem(editor,0,0)
                verify(point.x>=0&&point.x+button.width<=editor.width+1)
            }
        }
        function test_manual_drawing_is_inline_and_only_visible_in_manual_mode() {
            const control=createTemporaryObject(protectionControl,fixture)
            verify(control)
            compare(control.expanded,true)
            const select=findChild(control,"fixture-hud-mode")
            verify(select)
            compare(findChild(control,"fixture-hud-draw-rect"),null)
            select.picked("2")
            tryCompare(backend,"hudProtect",2)
            const button=findChild(control,"fixture-hud-draw-rect")
            verify(button)
            mouseClick(button)
            compare(backend.exclusionState.drawShape,"rect")
            compare(backend.protectionState.drawShape,"")
            select.picked("1")
            tryCompare(backend,"hudProtect",1)
            tryVerify(() => findChild(control,"fixture-hud-draw-rect") === null)
        }
        function test_outline_toggle_and_storage_index_selection() {
            editor.hud=true
            backend.patch(true,{regions:[{index:3,left:.1,top:.2,right:.5,bottom:.6,ellipse:false}]})
            wait(30)
            const toggle=findChild(editor,"fixture-mask-show-regions")
            mouseClick(toggle)
            compare(backend.exclusionOverlayVisible,true)
            mouseClick(toggle)
            compare(backend.exclusionOverlayVisible,false)
            mouseClick(findChild(editor,"fixture-mask-select-0"))
            compare(backend.exclusionState.selected,3)
            compare(backend.exclusionOverlayVisible,true)
            compare(backend.exclusionState.enabled,true)
        }
        function test_fg_protection_group_and_anti_flicker_switch() {
            backend.fgBackendName="vfg"
            backend.fgAntiFlicker=false
            const control=createTemporaryObject(protectionControl,fixture)
            verify(control)
            compare(control.label,"补帧保护")
            compare(findChild(control,"fixture-hud-hud-lock-switch").Accessible.name, "GTA6 HUD 自动锁定")
            compare(findChild(control,"fixture-hud-mode").Accessible.name, "GTA6 准心/HUD 保护")
            compare(findChild(control,"fixture-hud-subtitle-hold").Accessible.name, "GTA6 游戏字幕防拖影")
            compare(findChild(control,"fixture-hud-dynamic-hud").Accessible.name, "GTA6 动态 HUD 保护")
            const sw=findChild(control,"fixture-hud-fg-anti-flicker")
            verify(sw)
            compare(sw.checked,false)
            compare(sw.enabled,true)
            mouseClick(sw)
            tryCompare(backend,"fgAntiFlicker",true)
            compare(sw.checked,true)
            backend.fgBackendName="xess"
            tryCompare(sw,"enabled",false)
            backend.fgBackendName="vfg"
            backend.fgAntiFlicker=false
        }
    }
}
