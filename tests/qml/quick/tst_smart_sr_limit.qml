import QtQuick
import QtTest
import Veyra
import VeyraTest 1.0

// The smart SR limit: shown with smart SR only, and it offers 1080p, 1440p, 1760p and no limit.
Item {
    id: root
    width: 560; height: 720
    SrStageEditor {
        id: editor
        x: 10; y: 10; width: 520
        namePrefix: "t-sr"
    }
    TestCase {
        name: "SmartSrLimit"
        when: windowShown
        property var savedCapabilities
        property int savedQuality
        function init() {
            savedCapabilities = veyra.effectCapabilities
            savedQuality = veyra.videoSrQuality
            const caps = Object.assign({}, savedCapabilities)
            caps.sr = {available: true, reason: ""}
            for (const q of [2, 4, 13]) caps["sr" + q] = {available: true, reason: ""}
            veyra.effectCapabilities = caps
            veyra.videoSrQuality = 4
        }
        function cleanup() {
            veyra.smartSr = false
            veyra.smartSrLimit = 1760
            veyra.videoSrQuality = savedQuality
            veyra.effectCapabilities = savedCapabilities
        }
        function child(name) {
            const c = findChild(editor, "t-sr-" + name)
            verify(c !== null, name)
            return c
        }
        function test_shown_with_smart_sr_only() {
            const limit = child("smart-sr-limit")
            compare(limit.visible, false)
            veyra.smartSr = true
            compare(limit.visible, true)
            compare(limit.value, "1760p")
            veyra.videoSrQuality = 13
            compare(limit.visible, false)
        }
        // The 4K notice offers smart SR unless it is on and may run: with a shrink after SR it is
        // only a switch that does nothing, and one click sets that right.
        function test_one_click_unless_in_use() {
            const button = child("sr-oneclick-smart")
            veyra.srUnscaled4kNotice = true
            compare(button.visible, true)
            veyra.smartSr = true
            compare(button.visible, false)
            veyra.srOutput = 2
            compare(button.visible, true)
            veyra.srOutput = 0
            veyra.srUnscaled4kNotice = false
        }
        function test_choices() {
            veyra.smartSr = true
            const limit = child("smart-sr-limit")
            compare(limit.options.map(o => o.id), ["1080", "1440", "1760", "0"])
            for (const option of limit.options) {
                limit.picked(option.id)
                compare(veyra.smartSrLimit, Number(option.id))
                compare(limit.value, option.label)
            }
        }
    }
}
