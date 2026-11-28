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
        label: qsTr("英伟达低延迟")
        hintBelow: true
        hint: !root.available ? qsTr("需要 NVIDIA 显卡") : ""
        VSeg {
            objectName: root.namePrefix+"-nvidia-low-latency"
            enabled: root.available
            opacity: enabled ? 1 : 0.4
            options: [{id:"0",label:qsTr("关")},{id:"1",label:qsTr("开")},{id:"2",label:qsTr("开+增强")}]
            // Another adapter shows 关: the NVIDIA choice is kept for the next
            // NVIDIA session but does nothing there.
            current: root.available ? String(Math.max(0, Math.min(2, Number(root.backend.nvidiaLowLatency || 0)))) : "0"
            onPicked: id => root.backend.nvidiaLowLatency=Number(id)
        }
    }
    VRow {
        objectName: root.namePrefix+"-latency-profile-row"
        label: qsTr("采集延迟策略")
        hintBelow: true
        hint: Number(root.backend.latencyProfile || 0) === 1
            ? qsTr("极速竞技：跳过非补帧防抖缓冲、缩短补帧滞后储备、开启 Reflex 加速与低延迟送显")
            : (Number(root.backend.latencyProfile || 0) === 2
                ? qsTr("丝滑防抖：完整防抖与储备，适合观影或抖动较大的 USB 采集卡")
                : qsTr("均衡低延迟：默认推荐，兼顾超低延迟与画面稳定性"))
        VSeg {
            objectName: root.namePrefix+"-latency-profile"
            options: [{id:"0",label:qsTr("均衡")},{id:"1",label:qsTr("极速竞技")},{id:"2",label:qsTr("丝滑防抖")}]
            current: String(Math.max(0, Math.min(2, Number(root.backend.latencyProfile || 0))))
            onPicked: id => root.backend.latencyProfile=Number(id)
        }
    }
    Text {
        Layout.fillWidth: true
        text: root.backend.running ? root.backend.presentationStatus : qsTr("打开视频后生效")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
}
