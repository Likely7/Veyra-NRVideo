import QtQuick
import QtTest
import Veyra

Item {
    width: 760; height: 600
    QtObject {
        id: veyra
        property var captureDevices: []
        property string captureDeviceId: ""
        readonly property string captureDeviceLabel: captureDeviceId
        property bool captureQueryBusy: false
        signal captureChanged()
        function captureAutoAdapt(game) { return {plans: [], card: captureDeviceId} }
    }
    CaptureAutoAdaptPanel { id: panel; width: 700 }
    TestCase {
        name: "CaptureAutoAdapt"
        when: windowShown
        function cleanup() {
            panel.open = false
            veyra.captureDevices = []
            veyra.captureDeviceId = ""
        }
        function test_pick_and_reopen() {
            const a = {id: "A", label: "A", virtual: false}
            const b = {id: "B", label: "B", virtual: false}
            veyra.captureDeviceId = "B"
            for (const devices of [[a, b], [b, a]]) {
                veyra.captureDevices = devices
                panel.open = true
                tryCompare(panel, "chooseDevice", true)
                verify(waitForRendering(panel))
                const button = findChild(panel, "capture-auto-adapt-device")
                verify(button !== null)
                compare(button.text, devices[0].label)
                const before = panel.revision
                mouseClick(button)
                tryCompare(panel, "chooseDevice", false)
                compare(panel.revision, before + 1)
                compare(veyra.captureDeviceId, devices[0].id)
                compare(panel.result.card, devices[0].id)
                panel.open = false
                wait(0)
            }
        }
        function test_only_real_device_selected_automatically() {
            veyra.captureDevices = [{id: "OBS", label: "OBS", virtual: true},
                                    {id: "A", label: "A", virtual: false}]
            panel.open = true
            tryCompare(veyra, "captureDeviceId", "A")
            compare(panel.chooseDevice, false)
            compare(panel.result.card, "A")
        }
    }
}
