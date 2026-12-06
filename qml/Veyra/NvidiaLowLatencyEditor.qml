import QtQuick
import QtQuick.Layouts
ColumnLayout {
    id: root
    property string namePrefix: "list"
    property var backend: veyra
    readonly property bool available: root.backend.nvidiaLowLatencyAvailable === true
    Layout.fillWidth: true
    spacing: 4
    VRow {
        objectName: root.namePrefix+"-nvidia-low-latency-row"
        label: qsTr("NVIDIA Low Latency")
        hintBelow: true
        hint: !root.available ? qsTr("Requires an NVIDIA GPU") : ""
        VSeg {
            objectName: root.namePrefix+"-nvidia-low-latency"
            enabled: root.available
            opacity: enabled ? 1 : 0.4
            options: [{id:"0",label:qsTr("Off")},{id:"1",label:qsTr("On")}]
            // Another adapter shows off: the NVIDIA choice is kept for the next
            // NVIDIA session but does nothing there.
            current: root.available ? (root.backend.nvidiaLowLatency > 0 ? "1" : "0") : "0"
            onPicked: id => root.backend.nvidiaLowLatency=Number(id)
        }
    }
    VRow {
        objectName: root.namePrefix+"-latency-profile-row"
        label: qsTr("Capture Latency Profile")
        hintBelow: true
        hint: Number(root.backend.latencyProfile || 0) === 1
            ? qsTr("Ultra-Low Latency: bypasses non-FG jitter buffering and trims the FG lag reserve so frames are presented earlier")
            : (Number(root.backend.latencyProfile || 0) === 2
                ? qsTr("Smooth Anti-Jitter: full pacing buffer and reserve, ideal for movies or jittery USB capture cards")
                : qsTr("Balanced Low Latency: default recommendation balancing ultra-low latency and frame pacing stability"))
        VSeg {
            objectName: root.namePrefix+"-latency-profile"
            options: [{id:"0",label:qsTr("Balanced")},{id:"1",label:qsTr("Ultra-Low Latency")},{id:"2",label:qsTr("Smooth Anti-Jitter")}]
            current: String(Math.max(0, Math.min(2, Number(root.backend.latencyProfile || 0))))
            onPicked: id => root.backend.latencyProfile=Number(id)
        }
    }
    Text {
        Layout.fillWidth: true
        text: root.backend.running ? root.backend.presentationStatus : qsTr("Applies when a video is opened")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
}
