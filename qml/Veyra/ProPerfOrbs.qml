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
        label: qsTr("Processing time")
        tip: qsTr("1 s avg GPU time; ring = share of frame budget") + (veyra.stageBudgetMs > 0 ? " " + veyra.stageBudgetMs.toFixed(1) + " ms" : "") + qsTr(" · Click to open performance diagnostics")
    }
    ProPerfOrb {
        size: parent.size
        showLabel: parent.showLabels
        known: veyra.gpuUtilizationKnown
        fraction: veyra.gpuUtilization / 100
        value: known ? Math.round(veyra.gpuUtilization) + "%" : "—"
        label: qsTr("GPU usage")
        tip: qsTr("Windows GPU engine usage (") + (veyra.gpuMonitorName || qsTr("All GPUs")) + qsTr("), sampled every second; change monitored GPU in Settings → Performance · Click to open diagnostics")
    }
    // How much of one source frame's time the enhancement chain uses (the plan's
    // "Load budget = time taken / budget"). It used to show output fps / target fps, which
    // reads 100% whenever the output keeps up, however light the load.
    ProPerfOrb {
        size: parent.size
        showLabel: parent.showLabels
        known: veyra.chainTotalMsKnown && veyra.stageBudgetMs > 0
        fraction: known ? veyra.chainTotalMs / veyra.stageBudgetMs : 0
        value: known ? Math.round(veyra.chainTotalMs / veyra.stageBudgetMs * 100) + "%" : "—"
        label: qsTr("Load budget")
        tip: qsTr("Enhancement GPU time vs. frame budget (") + veyra.stageBudgetMs.toFixed(1)
             + qsTr(" ms); above 100% it cannot keep up with the source frame rate. Current state: ") + veyra.runStatus + qsTr(" · Click to open performance diagnostics")
    }
}
