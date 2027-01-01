import QtQuick
import QtTest
import Veyra
import VeyraTest 1.0

// The resolution a video file was enlarged from: nothing by default, with or without smart SR, greyed
// out where it does not apply, and only heights the file can come from.
Item {
    id: root
    width: 560; height: 760
    SrStageEditor {
        id: editor
        x: 10; y: 10; width: 520
        namePrefix: "t-sr"
    }
    TestCase {
        name: "SrSource"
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
            veyra.dualSrEnabled = false
            veyra.srSourceHeight = 0
            veyra.srSourceHeights = [240, 360, 480, 540, 720, 900, 1080, 1440]
            veyra.srSourceStatus = ""
            veyra.isCapture = false
            veyra.videoSrQuality = savedQuality
            veyra.effectCapabilities = savedCapabilities
        }
        function child(name) {
            const c = findChild(editor, "t-sr-" + name)
            verify(c !== null, name)
            return c
        }
        function test_where_it_applies() {
            const source = child("sr-source")
            compare(source.visible, true)
            compare(source.enabled, true)
            compare(source.value, qsTr("不处理"))
            veyra.smartSr = true
            compare(source.enabled, true)
            veyra.isCapture = true
            compare(source.enabled, false)
            veyra.isCapture = false
            veyra.dualSrEnabled = true
            compare(source.enabled, false)
            veyra.dualSrEnabled = false
            veyra.videoSrQuality = 13
            compare(source.visible, false)
        }
        function test_choices() {
            const source = child("sr-source")
            compare(source.options.map(o => o.id), ["0", "240", "360", "480", "540", "720", "900", "1080", "1440"])
            for (const option of source.options) {
                source.picked(option.id)
                compare(veyra.srSourceHeight, Number(option.id))
                compare(source.value, option.label)
            }
        }
        function test_heights_of_the_file() {
            const source = child("sr-source")
            const before = source.options
            veyra.srSourceHeights = [240, 360, 480, 540, 720, 900, 1080, 1440]
            verify(source.options === before, "the same heights leave an open list alone")
            veyra.srSourceHeights = [240, 360]
            compare(source.options.map(o => o.id), ["0", "240", "360"])
            veyra.srSourceHeights = []
            compare(source.options.map(o => o.id), ["0"])
        }
        function test_status() {
            const status = child("sr-source-status")
            compare(status.visible, false)
            veyra.srSourceStatus = "360p"
            compare(status.visible, true)
            compare(status.text, "360p")
        }
    }
}
