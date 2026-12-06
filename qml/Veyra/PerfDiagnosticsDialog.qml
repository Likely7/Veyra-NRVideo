// Settings → About → Performance Diagnostics. veyra.perfDiagnostics records, analyzes and packs;
// this dialog only starts it and shows what came out (PerfDiagnostics.h).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dialog
    objectName: "perf-diagnostics-dialog"
    parent: Overlay.overlay
    // A separate window: stays above the native video window, also in fullscreen.
    popupType: Popup.Window
    // Implicit, not explicit, size: a window popup re-sizes itself from its
    // implicit size when it is opened again, which would drop a width binding.
    implicitWidth: Math.min(560, parent ? parent.width - 32 : 560)
    implicitHeight: body.implicitHeight + 36
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? (parent.height - height) / 2 : 0
    padding: 18
    modal: true
    dim: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    readonly property var diag: veyra.perfDiagnostics
    readonly property string state: diag ? diag.state : "idle"
    readonly property var scanout: (diag && diag.scanoutSummary) ? diag.scanoutSummary : ({})
    property int minutes: 5

    function clock(seconds) {
        const s = Math.max(0, Math.floor(seconds))
        return String(Math.floor(s / 60)).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0")
    }
    function severityColor(severity) {
        return severity === "high" ? Theme.err : severity === "medium" ? Theme.warn : severity === "pass" ? Theme.ok : Theme.t2
    }
    function scanoutColor(verdict) {
        return verdict === "pass" ? Theme.ok : verdict === "warn" ? Theme.warn : verdict === "fail" ? Theme.err : Theme.t3
    }
    function scanoutBadgeBg(verdict) {
        return verdict === "pass" ? Theme.okGlow : verdict === "warn" ? Theme.warnGlow : verdict === "fail" ? Theme.errGlow : Theme.tint(0.08)
    }

    background: Rectangle {
        objectName: "videoCover"
        property real coverRadius: 16
        radius: 16; color: Theme.dialog
        border.width: 1; border.color: Theme.stroke2
    }

    contentItem: ColumnLayout {
        id: body
        // Wrapped texts below use preferredWidth 0 so their single-line width
        // never widens the dialog; the body takes the popup's width.
        width: dialog.availableWidth
        spacing: 14

        Text {
            text: qsTr("Performance diagnostics")
            color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsH2; font.weight: Font.DemiBold
        }

        // --- idle: choose and start -----------------------------------------
        ColumnLayout {
            visible: dialog.state === "idle"
            Layout.fillWidth: true
            spacing: 12
            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                wrapMode: Text.WordWrap
                color: Theme.t2; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody
                text: qsTr("Records frame times, system load and the log for a while, then analyses them and writes a report. Use Veyra as usual meanwhile and press Ctrl+Alt+M when it stutters. The data stays on this PC; you decide whom to send it to.")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Text { text: qsTr("Length"); color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody }
                VSeg {
                    objectName: "perf-diagnostics-minutes"
                    options: [{ id: "3", label: qsTr("3 min") }, { id: "5", label: qsTr("5 min") }, { id: "10", label: qsTr("10 min") }]
                    current: String(dialog.minutes)
                    onPicked: id => dialog.minutes = Number(id)
                }
            }
            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                wrapMode: Text.WrapAnywhere
                color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                text: qsTr("Saved to: %1").arg(dialog.diag ? dialog.diag.outputRoot : "")
            }
            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                visible: dialog.diag && !dialog.diag.analyzerAvailable
                wrapMode: Text.WordWrap
                color: Theme.warn; font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                text: qsTr("Analyzer (veyra_frame_analyzer.exe) not found; only the raw data will be saved.")
            }
        }

        // --- recording ---------------------------------------------------------
        ColumnLayout {
            visible: dialog.state === "recording"
            Layout.fillWidth: true
            spacing: 10
            Text {
                text: qsTr("Recording %1 / %2").arg(dialog.clock(dialog.diag ? dialog.diag.elapsedSeconds : 0))
                                          .arg(dialog.clock(dialog.diag ? dialog.diag.durationSeconds : 0))
                color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: 18
            }
            Rectangle {
                Layout.fillWidth: true
                height: 4; radius: 2; color: Theme.stroke2
                Rectangle {
                    height: parent.height; radius: 2; color: Theme.accent
                    width: parent.width * (dialog.diag && dialog.diag.durationSeconds > 0
                                           ? Math.min(1, dialog.diag.elapsedSeconds / dialog.diag.durationSeconds) : 0)
                }
            }
            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                wrapMode: Text.WordWrap
                color: Theme.t2; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody
                text: qsTr("You can close this window and keep using Veyra. Press Ctrl+Alt+M when it stutters (%1 marks so far).").arg(dialog.diag ? dialog.diag.marks : 0)
            }
        }

        // --- analysing -----------------------------------------------------
        RowLayout {
            visible: dialog.state === "analyzing"
            spacing: 10
            VSpinner { size: 22 }
            Text { text: qsTr("Analysing and packing; this usually takes a few seconds to half a minute…"); color: Theme.t2; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody }
        }

        // --- result ----------------------------------------------------------
        ColumnLayout {
            visible: dialog.state === "done" || dialog.state === "failed"
            Layout.fillWidth: true
            spacing: 10
            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                visible: dialog.diag && dialog.diag.headline.length > 0
                wrapMode: Text.WordWrap
                color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody
                text: dialog.diag ? dialog.diag.headline : ""
            }
            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                visible: dialog.diag && dialog.diag.message.length > 0
                wrapMode: Text.WordWrap
                color: dialog.state === "failed" ? Theme.warn : Theme.t2
                font.family: Theme.fontUi; font.pixelSize: Theme.fsBody
                text: dialog.diag ? dialog.diag.message : ""
            }
            Rectangle {
                id: scanoutCard
                objectName: "perf-diagnostics-scanout-card"
                visible: !!(dialog.diag && dialog.diag.scanoutSummary && dialog.diag.scanoutSummary.hasData)
                Layout.fillWidth: true
                implicitHeight: scanoutColumn.implicitHeight + 18
                radius: 10
                color: Theme.card2
                Rectangle {
                    width: 3; radius: 1.5
                    anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 8 }
                    color: dialog.scanoutColor(dialog.scanout.verdict || "")
                }
                ColumnLayout {
                    id: scanoutColumn
                    anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 20; rightMargin: 12; topMargin: 9 }
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 0
                            elide: Text.ElideRight
                            text: qsTr("True Display Scanout")
                            color: Theme.t1
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsBody
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            objectName: "perf-diagnostics-scanout-badge"
                            visible: !!(dialog.scanout.verdictText && dialog.scanout.verdictText.length > 0)
                            implicitWidth: scanoutBadgeText.implicitWidth + 14
                            implicitHeight: Theme.tagHeight
                            radius: 6
                            color: dialog.scanoutBadgeBg(dialog.scanout.verdict || "")
                            Layout.alignment: Qt.AlignVCenter
                            Text {
                                id: scanoutBadgeText
                                anchors.centerIn: parent
                                text: dialog.scanout.verdictText || ""
                                color: (dialog.scanout.verdict === "pass" || dialog.scanout.verdict === "warn" || dialog.scanout.verdict === "fail")
                                       ? dialog.scanoutColor(dialog.scanout.verdict)
                                       : Theme.t2
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsEyebrow
                                font.weight: Font.DemiBold
                                font.variableAxes: Theme.axesDemiBold
                            }
                        }
                    }
                    Text {
                        objectName: "perf-diagnostics-scanout-metrics"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 0
                        wrapMode: Text.WordWrap
                        text: dialog.scanout.supported ? (dialog.scanout.metricsText || "") : (dialog.scanout.detail || "")
                        visible: text.length > 0
                        color: Theme.t2
                        font.family: dialog.scanout.supported ? Theme.fontMono : Theme.fontUi
                        font.pixelSize: Theme.fsSmall
                    }
                    Text {
                        objectName: "perf-diagnostics-scanout-detail"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 0
                        wrapMode: Text.WordWrap
                        visible: !!(dialog.scanout.supported && dialog.scanout.detail && dialog.scanout.detail.length > 0)
                        text: dialog.scanout.detail || ""
                        color: Theme.t3
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsEyebrow
                    }
                }
            }
            Repeater {
                model: dialog.diag ? dialog.diag.findings : []
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: findingColumn.implicitHeight + 20
                    radius: 10
                    color: Theme.card2
                    Rectangle { width: 3; radius: 1.5; anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 8 }
                                color: dialog.severityColor(modelData.severity) }
                    ColumnLayout {
                        id: findingColumn
                        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 20; rightMargin: 12; topMargin: 10 }
                        spacing: 4
                        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: modelData.title; color: Theme.t1
                               font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold }
                        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: modelData.advice; color: Theme.t2
                               font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall }
                        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: modelData.evidence.length > 0
                               text: modelData.evidence; color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall }
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                visible: dialog.diag && dialog.diag.zipPath.length > 0
                wrapMode: Text.WrapAnywhere
                color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                text: qsTr("Package: %1 (send it to the developer with your report)").arg(dialog.diag ? dialog.diag.zipPath : "")
            }
        }

        // --- buttons ---------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            VButton {
                visible: dialog.state === "idle"
                text: qsTr("Cancel"); onClicked: dialog.close()
            }
            VButton {
                objectName: "perf-diagnostics-start"
                visible: dialog.state === "idle"
                primary: true
                text: qsTr("Start diagnostics")
                onClicked: if (dialog.diag && dialog.diag.start(dialog.minutes)) dialog.close()
            }
            VButton {
                visible: dialog.state === "recording"
                text: qsTr("Mark")
                onClicked: dialog.diag.mark()
            }
            VButton {
                objectName: "perf-diagnostics-stop"
                visible: dialog.state === "recording"
                text: qsTr("End now")
                onClicked: dialog.diag.stop()
            }
            VButton {
                visible: dialog.state === "recording" || dialog.state === "analyzing"
                text: qsTr("Hide"); onClicked: dialog.close()
            }
            VButton {
                visible: dialog.state === "done"
                primary: true
                text: qsTr("Open report"); onClicked: dialog.diag.openReport()
            }
            VButton {
                visible: dialog.state === "done" || dialog.state === "failed"
                text: qsTr("Show in folder"); onClicked: dialog.diag.openFolder()
            }
            VButton {
                visible: dialog.state === "done" && dialog.diag && dialog.diag.zipPath.length > 0
                text: qsTr("Copy path"); onClicked: dialog.diag.copyPath()
            }
            VButton {
                visible: dialog.state === "done" || dialog.state === "failed"
                text: qsTr("Done")
                onClicked: { dialog.diag.dismiss(); dialog.close() }
            }
        }
    }
}
