import QtQuick
import QtTest
import Veyra

Item {
    id: root
    width: 720
    height: 900

    QtObject {
        id: veyra
        property int writes: 0
        property bool captureFpsKnown: false
        property double captureFps: 0
        property bool decodeMsKnown: false
        property double decodeMs: 0
        property bool decodeP95Known: false
        property double decodeP95Ms: 0
        property bool chainTotalMsKnown: false
        property double chainTotalMs: 0
        property bool enhanceP95Known: false
        property double enhanceP95Ms: 0
        property bool presentLatencyKnown: false
        property double presentLatencyMs: 0
        property bool presentLatencyP95Known: false
        property double presentLatencyP95Ms: 0
        property double captureDropped: 12
        property double captureRateSkipped: 5
        property double dropBase: 0
        property double skipBase: 0
        readonly property double liveDropped: captureDropped >= dropBase ? captureDropped - dropBase : captureDropped
        readonly property double liveSkipped: captureRateSkipped >= skipBase ? captureRateSkipped - skipBase : captureRateSkipped
        property bool queuedFramesKnown: false
        property double queuedFrames: 0
        property bool commandSlotsKnown: false
        property double commandSlots: 0
        property var stageTimings: []
        property int displaySync: 2
        property int captureBufferMode: 0
        property bool lowLatency: false
        property bool fgLowQueue: false
        property bool nvidiaLowLatencyAvailable: true
        property int nvidiaLowLatency: 0
        property bool running: false
        property string presentationStatus: ""
        function resetLiveDiagnostics() {
            dropBase = captureDropped
            skipBase = captureRateSkipped
        }
        function noteWrite() { ++writes }
        onDisplaySyncChanged: noteWrite()
        onCaptureBufferModeChanged: noteWrite()
        onLowLatencyChanged: noteWrite()
        onFgLowQueueChanged: noteWrite()
        onNvidiaLowLatencyChanged: noteWrite()
    }

    ForkNotice { id: notice; fill: true }
    LiveDiagnosticsPanel { id: panel; active: true; width: 680 }

    TestCase {
        name: "LiveDiagnostics"
        when: windowShown

        function test_fork_notice() {
            verify(notice.noticeText.indexOf("CodyKoInABox") >= 0)
            verify(notice.noticeText.indexOf("官方") >= 0)
        }

        function test_unknown_is_not_zero_and_open_does_not_write() {
            const decode = findChild(panel, "live-decode")
            const fps = findChild(panel, "live-capture-fps")
            const present = findChild(panel, "live-present")
            const queue = findChild(panel, "live-queue")
            compare(decode.value, "—")
            compare(fps.value, "—")
            compare(present.value, "—")
            compare(queue.value, "—")
            compare(findChild(panel, "live-dropped").value, "12")
            compare(findChild(panel, "live-skipped").value, "5")
            compare(veyra.writes, 0)
            compare(veyra.displaySync, 2)
            compare(veyra.captureBufferMode, 0)
            compare(veyra.lowLatency, false)
            compare(veyra.nvidiaLowLatency, 0)
        }

        function test_measured_values_reset_and_gpu() {
            veyra.captureFpsKnown = true
            veyra.captureFps = 59.94
            veyra.decodeMsKnown = true
            veyra.decodeMs = 1.2
            veyra.decodeP95Known = true
            veyra.decodeP95Ms = 1.8
            veyra.chainTotalMsKnown = true
            veyra.chainTotalMs = 4.5
            veyra.enhanceP95Known = true
            veyra.enhanceP95Ms = 6
            veyra.presentLatencyKnown = true
            veyra.presentLatencyMs = 8.25
            veyra.presentLatencyP95Known = true
            veyra.presentLatencyP95Ms = 11
            veyra.queuedFramesKnown = true
            veyra.queuedFrames = 1
            veyra.commandSlotsKnown = true
            veyra.commandSlots = 2
            veyra.stageTimings = [
                { label: "超分", measured: true, ms: 1.5, p95: 2.25 },
                { label: "NR采样", measured: false, ms: 0, p95: 0 }
            ]
            compare(findChild(panel, "live-capture-fps").value, "59.94 fps")
            compare(findChild(panel, "live-decode").value, "1.20 / 1.80 ms")
            compare(findChild(panel, "live-enhance").value, "4.50 / 6.00 ms")
            compare(findChild(panel, "live-present").value, "8.25 / 11.00 ms")
            compare(findChild(panel, "live-queue").value, "1")
            compare(findChild(panel, "live-slots").value, "2")
            const gpu0 = findChild(panel, "live-gpu-0")
            const gpu1 = findChild(panel, "live-gpu-1")
            verify(gpu0 !== null)
            compare(gpu0.text, "1.50 / 2.25 ms")
            compare(gpu1.text, "—")

            const reset = findChild(panel, "live-diagnostics-reset")
            verify(reset !== null)
            reset.clicked()
            compare(findChild(panel, "live-dropped").value, "0")
            compare(findChild(panel, "live-skipped").value, "0")
            compare(findChild(panel, "live-decode").value, "1.20 / 1.80 ms")
        }
    }
}
