import QtQuick
import QtTest
import Veyra
import VeyraTest 1.0

// The resolution a video file was enlarged from: shown with smart SR only, greyed out for a capture,
// and it offers an estimate, seven heights and leaving files alone.
Item {
    id: root
    width: 560; height: 760
    SrStageEditor {
        id: editor
        x: 10; y: 10; width: 520
        namePrefix: "t-sr"
    }
    TestCase {
        name: "SmartSrFile"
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
            veyra.smartSrFile = 0
            veyra.smartSrFileHeights = [360, 480, 540, 720, 900, 1080, 1440]
            veyra.isCapture = false
            veyra.videoSrQuality = savedQuality
            veyra.effectCapabilities = savedCapabilities
        }
        function child(name) {
            const c = findChild(editor, "t-sr-" + name)
            verify(c !== null, name)
            return c
        }
        function test_shown_for_files_with_smart_sr() {
            const file = child("smart-sr-file")
            compare(file.visible, false)
            veyra.smartSr = true
            compare(file.visible, true)
            compare(file.enabled, true)
            compare(file.value, qsTr("自动估计"))
            veyra.isCapture = true
            compare(file.visible, true)
            compare(file.enabled, false)
            compare(child("smart-sr-limit").visible, true)
            veyra.isCapture = false
            veyra.videoSrQuality = 13
            compare(file.visible, false)
        }
        function test_choices() {
            veyra.smartSr = true
            const file = child("smart-sr-file")
            compare(file.options.map(o => o.id), ["0", "360", "480", "540", "720", "900", "1080", "1440", "1"])
            for (const option of file.options) {
                file.picked(option.id)
                compare(veyra.smartSrFile, Number(option.id))
                compare(file.value, option.label)
            }
        }
        function test_heights_of_the_file() {
            veyra.smartSr = true
            const file = child("smart-sr-file")
            const before = file.options
            veyra.smartSrFileHeights = [360, 480, 540, 720, 900, 1080, 1440]
            verify(file.options === before, "the same heights leave an open list alone")
            veyra.smartSrFileHeights = [360, 480, 540, 720, 900]
            compare(file.options.map(o => o.id), ["0", "360", "480", "540", "720", "900", "1"])
            veyra.smartSrFile = 1080
            compare(file.value, "1080p")
            veyra.smartSrFileHeights = []
            compare(file.options.map(o => o.id), ["0", "1"])
        }
    }
}
