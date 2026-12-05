// Settings → 性能. Reads counters the bridge already publishes. No capture,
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
        text: qsTr("下面的数字来自软件已经在计的计数。没有测到的显示 —，不会写成 0。采集帧率不是屏幕刷新率，送显延迟也不是 HDMI 到眼睛的时间。")
    }

    VGroup {
        VRow {
            objectName: "live-capture-fps"
            label: qsTr("采集帧率")
            hint: qsTr("采集回调帧率。文件播放没有这一项。")
            value: !panel.active ? "—" : (veyra.captureFpsKnown ? Number(veyra.captureFps).toFixed(2) + " fps" : "—")
        }
        VRow {
            objectName: "live-decode"
            label: qsTr("解码")
            hint: qsTr("最近一秒的解码 CPU 时间，平均 / P95。")
            value: !panel.active ? "—" : panel.pair(veyra.decodeMsKnown, veyra.decodeMs, veyra.decodeP95Known, veyra.decodeP95Ms)
        }
        VRow {
            objectName: "live-enhance"
            label: qsTr("增强")
            hint: qsTr("最近一秒同一帧里测到的增强处理，平均 / P95。不含未埋点的阶段。")
            value: !panel.active ? "—" : panel.pair(veyra.chainTotalMsKnown, veyra.chainTotalMs, veyra.enhanceP95Known, veyra.enhanceP95Ms)
        }
        VRow {
            objectName: "live-present"
            label: qsTr("送显延迟")
            hint: qsTr("真实帧从到达软件到送显返回，最近一秒平均 / P95。含调度，不含屏幕扫描。")
            value: !panel.active ? "—" : panel.pair(veyra.presentLatencyKnown, veyra.presentLatencyMs, veyra.presentLatencyP95Known, veyra.presentLatencyP95Ms)
        }
        VRow {
            objectName: "live-dropped"
            label: qsTr("丢帧")
            hint: qsTr("采集邮箱丢掉的帧。点「重置计数」只从当前值重新计，不改采集。")
            value: !panel.active ? "—" : String(Math.round(Number(veyra.liveDropped) || 0))
        }
        VRow {
            objectName: "live-skipped"
            label: qsTr("重复 / 抽帧跳过")
            hint: qsTr("内容去重丢掉的重复画面，以及 60→30 抽掉的帧。不是单独的重复检测器。")
            value: !panel.active ? "—" : String(Math.round(Number(veyra.liveSkipped) || 0))
        }
        VRow {
            objectName: "live-queue"
            label: qsTr("输出排队")
            hint: qsTr("呈现任务里还没送出的帧。不是系统合成队列。")
            value: !panel.active ? "—" : (veyra.queuedFramesKnown ? String(Math.round(Number(veyra.queuedFrames))) : "—")
        }
        VRow {
            objectName: "live-slots"
            label: qsTr("命令槽")
            hint: qsTr("当前还在飞的 GPU 命令槽。停下来时显示 —。")
            value: !panel.active ? "—" : (veyra.commandSlotsKnown ? String(Math.round(Number(veyra.commandSlots))) : "—")
        }
    }

    VGroup {
        VEyebrow { text: qsTr("GPU 时间 · 平均 / P95") }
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
            text: qsTr("没有可用的 GPU 时间戳。")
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
            text: qsTr("这些是软件里已有的低延迟选项。打开本页不会改它们。只有点选之后才写入，默认保持原样。设备缓冲要到下次连接采集才生效。NR 先行只在预览、并且 NR 和超分都开着时改变顺序。")
        }
        VRow {
            label: qsTr("显示同步")
            hint: qsTr("自动是现有的低延迟送显。")
            VSeg {
                objectName: "live-display-sync"
                options: [{ id: "0", label: qsTr("允许撕裂") }, { id: "1", label: qsTr("垂直同步") }, { id: "2", label: qsTr("自动") }]
                current: String(veyra.displaySync)
                onPicked: id => veyra.displaySync = Number(id)
            }
        }
        NvidiaLowLatencyEditor { namePrefix: "live" }
        VRow {
            visible: !veyra.nvidiaLowLatencyAvailable
            label: qsTr("低延迟队列")
            hint: qsTr("减少处理排队")
            VSwitch {
                objectName: "live-low-queue"
                checked: veyra.fgLowQueue
                onToggled: checked => veyra.fgLowQueue = checked
            }
        }
        VRow {
            label: qsTr("设备缓冲")
            hint: qsTr("自动：1080p 及以下 2 帧，更高 3 帧；最小 1 帧。下次连接生效。")
            VSeg {
                objectName: "live-capture-buffer"
                options: [{ id: "0", label: qsTr("自动") }, { id: "1", label: qsTr("最小") }, { id: "2", label: qsTr("驱动默认") }]
                current: String(veyra.captureBufferMode)
                onPicked: id => veyra.captureBufferMode = Number(id)
            }
        }
        VRow {
            label: qsTr("NR → SR · 全层")
            hint: qsTr("低延迟顺序，仅预览、全层同步")
            VSwitch {
                objectName: "live-nr-first"
                checked: veyra.lowLatency
                onToggled: checked => veyra.lowLatency = checked
            }
        }
        VRow {
            label: qsTr("计数")
            hint: qsTr("帧率和毫秒是滚动窗口，这次重置不动它们。")
            VButton {
                objectName: "live-diagnostics-reset"
                text: qsTr("重置计数")
                onClicked: veyra.resetLiveDiagnostics()
            }
        }
    }
}
