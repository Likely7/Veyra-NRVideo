// Settings → Performance. Reads counters the bridge already publishes. No capture,
// decode, or present changes, and no GPU readback from this panel.
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: panel
    // stageTimings builds a list. Read it only while this section is showing,
    // and keep that one list for the rows below.
    property bool active: false
    readonly property var gpuStages: active ? veyra.stageTimings : []
    spacing: 12

    function pair(known, mean, p95Known, p95) {
        if (!known) return "—"
        const meanText = Number(mean).toFixed(2)
        if (!p95Known) return meanText + " ms"
        return meanText + " / " + Number(p95).toFixed(2) + " ms"
    }

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsBody
        text: qsTr("These numbers come from counters the software already keeps. What was not measured is shown as —, not as 0. Capture frame rate is not the display refresh rate, and present latency is not the time from HDMI to your eye.")
    }

    VGroup {
        VRow {
            objectName: "live-capture-fps"
            label: qsTr("Capture frame rate")
            hint: qsTr("Capture callback frame rate. File playback does not have this.")
            value: !panel.active ? "—" : (veyra.captureFpsKnown ? Number(veyra.captureFps).toFixed(2) + " fps" : "—")
        }
        VRow {
            objectName: "live-decode"
            label: qsTr("Decode")
            hint: qsTr("Decode CPU time over the last second, mean / P95.")
            value: !panel.active ? "—" : panel.pair(veyra.decodeMsKnown, veyra.decodeMs, veyra.decodeP95Known, veyra.decodeP95Ms)
        }
        VRow {
            objectName: "live-enhance"
            label: qsTr("Enhanced")
            hint: qsTr("Enhancement work measured in the same frame over the last second, mean / P95. Stages without timestamps are not included.")
            value: !panel.active ? "—" : panel.pair(veyra.chainTotalMsKnown, veyra.chainTotalMs, veyra.enhanceP95Known, veyra.enhanceP95Ms)
        }
        VRow {
            objectName: "live-present"
            label: qsTr("Present latency")
            hint: qsTr("Real frame, from arrival in the software until present returns, mean / P95 over the last second. Includes scheduling, not display scanout.")
            value: !panel.active ? "—" : panel.pair(veyra.presentLatencyKnown, veyra.presentLatencyMs, veyra.presentLatencyP95Known, veyra.presentLatencyP95Ms)
        }
        VRow {
            objectName: "live-dropped"
            label: qsTr("Dropped frames")
            hint: qsTr("Frames the capture mailbox dropped. Reset counters starts again from the current value and does not change capture.")
            value: !panel.active ? "—" : String(Math.round(Number(veyra.liveDropped) || 0))
        }
        VRow {
            objectName: "live-skipped"
            label: qsTr("Repeat / cadence skip")
            hint: qsTr("Repeated pictures dropped by content dedup, and frames removed by 60→30. This is not a separate repeat detector.")
            value: !panel.active ? "—" : String(Math.round(Number(veyra.liveSkipped) || 0))
        }
        VRow {
            objectName: "live-queue"
            label: qsTr("Output queue")
            hint: qsTr("Frames still in the presentation job that have not been submitted. Not the system compositor queue.")
            value: !panel.active ? "—" : (veyra.queuedFramesKnown ? String(Math.round(Number(veyra.queuedFrames))) : "—")
        }
        VRow {
            objectName: "live-slots"
            label: qsTr("Command slots")
            hint: qsTr("GPU command slots still in flight. Shown as — while stopped.")
            value: !panel.active ? "—" : (veyra.commandSlotsKnown ? String(Math.round(Number(veyra.commandSlots))) : "—")
        }
    }

    VGroup {
        VEyebrow { text: qsTr("GPU time · mean / P95") }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.bottomMargin: 8
            visible: panel.active && panel.gpuStages.length === 0
            wrapMode: Text.WordWrap
            color: Theme.t3
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsSmall
            text: qsTr("No GPU timestamps are available.")
        }
        Repeater {
            model: panel.gpuStages.length
            delegate: RowLayout {
                required property int index
                readonly property var timing: panel.gpuStages[index] || ({})
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                Layout.bottomMargin: index === panel.gpuStages.length - 1 ? 8 : 0
                Text {
                    Layout.fillWidth: true
                    text: timing.label || ""
                    elide: Text.ElideRight
                    color: Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsSmall
                }
                Text {
                    objectName: "live-gpu-" + index
                    text: timing.measured ? Number(timing.ms).toFixed(2) + " / " + Number(timing.p95).toFixed(2) + " ms" : "—"
                    color: Theme.t1
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.fsSmall
                }
            }
        }
    }

    VGroup {
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 8
            wrapMode: Text.WordWrap
            color: Theme.t3
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsSmall
            text: qsTr("These are low-latency options the software already has. Opening this page does not change them. A value is written only after you select it, and the defaults stay as they are. Device buffering takes effect the next time capture connects. NR-first changes the order only in preview, and only while both NR and super-resolution are on.")
        }
        VRow {
            label: qsTr("Display sync")
            hint: qsTr("Automatic is the existing low-latency presentation path.")
            VSeg {
                objectName: "live-display-sync"
                options: [{ id: "0", label: qsTr("Allow tearing") }, { id: "1", label: qsTr("VSync") }, { id: "2", label: qsTr("Auto") }]
                current: String(veyra.displaySync)
                onPicked: id => veyra.displaySync = Number(id)
            }
        }
        NvidiaLowLatencyEditor { namePrefix: "live" }
        VRow {
            visible: !veyra.nvidiaLowLatencyAvailable
            label: qsTr("Low-latency queue")
            hint: qsTr("Reduce processing queue depth")
            VSwitch {
                objectName: "live-low-queue"
                checked: veyra.fgLowQueue
                onToggled: checked => veyra.fgLowQueue = checked
            }
        }
        VRow {
            label: qsTr("Device buffers")
            hint: qsTr("Automatic: 2 frames at 1080p and below, 3 above that; minimum 1 frame. Takes effect on the next connection.")
            VSeg {
                objectName: "live-capture-buffer"
                options: [{ id: "0", label: qsTr("Auto") }, { id: "1", label: qsTr("Minimum") }, { id: "2", label: qsTr("Driver default") }]
                current: String(veyra.captureBufferMode)
                onPicked: id => veyra.captureBufferMode = Number(id)
            }
        }
        VRow {
            label: qsTr("NR → SR · all layers")
            hint: qsTr("Low-latency order, preview only, all layers in sync")
            VSwitch {
                objectName: "live-nr-first"
                checked: veyra.lowLatency
                onToggled: checked => veyra.lowLatency = checked
            }
        }
        VRow {
            label: qsTr("Counters")
            hint: qsTr("Frame rate and milliseconds are a rolling window. This reset does not clear them.")
            VButton {
                objectName: "live-diagnostics-reset"
                text: qsTr("Reset counters")
                onClicked: veyra.resetLiveDiagnostics()
            }
        }
    }
}
