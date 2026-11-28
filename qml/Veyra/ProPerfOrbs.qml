// Professional-view reusable presentation component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Effects

RowLayout {
    id: orbsRow
    property int size: 56
    property bool showLabels: true
    signal diagnosticsRequested()
    spacing: 10
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: orbsRow.diagnosticsRequested() }
    ProPerfOrb {
        size: parent.size
        showLabel: parent.showLabels
        known: veyra.chainTotalMsKnown && veyra.stageBudgetMs > 0
        fraction: known ? veyra.chainTotalMs / veyra.stageBudgetMs : 0
        value: veyra.chainTotalMsKnown ? veyra.chainTotalMs.toFixed(1) + "ms" : "—"
        label: qsTr("处理耗时")
        tip: qsTr("增强链最近一秒平均耗时，环 = 占单帧时间预算") + (veyra.stageBudgetMs > 0 ? " " + veyra.stageBudgetMs.toFixed(1) + " ms" : "") + qsTr(" 的比例 · 点击打开性能诊断")
    }
    ProPerfOrb {
        size: parent.size
        showLabel: parent.showLabels
        known: veyra.gpuUtilizationKnown
        fraction: veyra.gpuUtilization / 100
        value: known ? Math.round(veyra.gpuUtilization) + "%" : "—"
        label: qsTr("GPU 占用")
        tip: qsTr("Windows GPU 引擎占用率（") + (veyra.gpuMonitorName || qsTr("全部显卡")) + qsTr("），每秒采样；可在「设置 → 性能」更换监控显卡 · 点击打开性能诊断")
    }
    // How much of one source frame's time the enhancement chain uses (the plan's
    // "负载预算 = 耗时 / 预算"). It used to show output fps / target fps, which
    // reads 100% whenever the output keeps up, however light the load.
    ProPerfOrb {
        size: parent.size
        showLabel: parent.showLabels
        known: veyra.chainTotalMsKnown && veyra.stageBudgetMs > 0
        fraction: known ? veyra.chainTotalMs / veyra.stageBudgetMs : 0
        value: known ? Math.round(veyra.chainTotalMs / veyra.stageBudgetMs * 100) + "%" : "—"
        label: qsTr("负载预算")
        tip: qsTr("增强链 GPU 耗时占单帧时间预算（") + veyra.stageBudgetMs.toFixed(1)
             + qsTr(" ms）的比例；超过 100% 就跟不上源帧率。当前状态：") + veyra.runStatus + qsTr(" · 点击打开性能诊断")
    }
}
