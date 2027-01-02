import QtQuick
import QtTest
import Veyra
import VeyraTest 1.0

// Regression test: AI 1:1 Deblur ("rtx-db", videoSrQuality 12..15) keeps the
// RTX VSR ModelStrength slider visible while hiding upscaling-only controls.
Item {
    id: root
    width: 560; height: 720
    SrStageEditor {
        id: editor
        x: 10; y: 10; width: 520
        namePrefix: "t-sr"
    }
    TestCase {
        name: "SrDeblurStrength"
        when: windowShown
        property var savedCapabilities
        property int savedQuality
        property int savedStrength
        property bool savedDualSr
        property int savedSecond
        function init() {
            savedCapabilities = veyra.effectCapabilities
            savedQuality = veyra.videoSrQuality
            savedStrength = veyra.vsrStrength
            savedDualSr = veyra.dualSrEnabled
            savedSecond = veyra.dualSrQuality
            const caps = Object.assign({}, savedCapabilities)
            caps.sr = {available: true, reason: ""}
            for (const q of [2, 5, 12, 13, 14, 15]) caps["sr" + q] = {available: true, reason: ""}
            veyra.effectCapabilities = caps
            veyra.dualSrEnabled = false
            veyra.vsrStrength = 100
        }
        function cleanup() {
            veyra.dualSrEnabled = savedDualSr
            veyra.dualSrQuality = savedSecond
            veyra.srKeptTiers = [1, 1]
            veyra.vsrStrength = savedStrength
            veyra.videoSrQuality = savedQuality
            veyra.effectCapabilities = savedCapabilities
        }
        function child(name) {
            const c = findChild(editor, "t-sr-" + name)
            verify(c !== null, name)
            return c
        }
        function test_deblur_shows_vsr_strength_and_hides_upscale_rows() {
            for (const q of [12, 13, 14, 15]) {
                veyra.videoSrQuality = q
                compare(editor.algorithm, "rtx-db")
                compare(editor.deblur, true)
                const slider = child("vsr-strength")
                verify(slider.visible, "vsr-strength visible for quality " + q)
                verify(slider.parent.visible, "vsr-strength row visible for quality " + q)
                compare(child("sr-target").visible, false)
                compare(child("dual-sr-toggle").visible, false)
            }
            child("vsr-strength").moved(65)
            compare(veyra.vsrStrength, 65)
        }
        function test_non_rtx_sr_hides_vsr_strength() {
            veyra.videoSrQuality = 5
            compare(editor.deblur, false)
            compare(child("vsr-strength").visible, false)
        }
        // Issue 729: the second pass comes back from FSR at its own tier, not at medium or the base's.
        function test_second_pass_comes_back_at_its_tier() {
            veyra.srKeptTiers = [0, 3]
            veyra.dualSrQuality = 5
            child("dual-sr-algorithm").picked("rtx")
            compare(veyra.dualSrQuality, 4)
        }
    }
}
