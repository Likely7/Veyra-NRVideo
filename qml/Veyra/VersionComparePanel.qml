// Settings -> Compare with original. Measures the original Veyra install and
// this build on the same scene, then shows the two side by side.
// `compare` is the VersionCompare object (VersionCompare.h, context property
// vyCompare); the page only starts runs and shows what came out.
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

ColumnLayout {
    id: panel
    objectName: "version-compare"
    property var compare: null
    // The settings section is shown: load the last session, poll the original.
    property bool active: visible
    // Which statistic the table shows: mean | p50 | p95 | p99.
    property string stat: "p50"
    property real motionDy: 0
    readonly property string state: compare ? compare.state : "idle"
    readonly property bool busy: state !== "idle"
    readonly property var original: compare ? (compare.original || ({})) : ({})
    readonly property var fork: compare ? (compare.fork || ({})) : ({})
    readonly property var rows: compare ? (compare.results || []) : []
    readonly property bool bothMeasured: !!original.measured && !!fork.measured
    readonly property bool canCompare: bothMeasured && rows.length > 0
    spacing: 12
    Layout.fillWidth: true

    onActiveChanged: if (active && compare) compare.activate()
    Component.onCompleted: if (active && compare) compare.activate()

    Timer {
        interval: 2000
        repeat: true
        running: panel.active && !!panel.compare && !panel.busy
        onTriggered: panel.compare.refreshRunning()
    }

    function clock(seconds) {
        const s = Math.max(0, Math.floor(seconds))
        return String(Math.floor(s / 60)).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0")
    }
    function fmt(value, unit) {
        if (value === undefined || value === null || isNaN(value)) return "—"
        const abs = Math.abs(value)
        const digits = unit === "ms" ? (abs < 10 ? 2 : 1) : (abs < 10 ? 1 : 0)
        return Number(value).toFixed(digits) + (unit === "%" ? "%" : " " + unit)
    }
    function signed(value, unit) {
        if (value === undefined || value === null || isNaN(value)) return "—"
        return (value > 0 ? "+" : value < 0 ? "−" : "±") + fmt(Math.abs(value), unit)
    }
    function percent(delta, base) {
        if (!base || Math.abs(base) < 1e-9) return ""
        const p = delta / Math.abs(base) * 100
        return " (" + (p > 0 ? "+" : p < 0 ? "−" : "±") + Math.abs(p).toFixed(Math.abs(p) < 10 ? 1 : 0) + "%)"
    }
    function verdictColor(v) { return v < 0 ? Theme.ok : v > 0 ? Theme.err : Theme.t2 }
    function sideStatus(info, which) {
        if (panel.state === "countdown" && compare.side === which)
            return qsTr("Starting in %1 s · switch to the picture now").arg(compare.countdownSeconds)
        if (panel.state === "collecting" && compare.side === which)
            return qsTr("Measuring %1 / %2").arg(clock(compare.elapsedSeconds)).arg(clock(compare.seconds))
        if (panel.state === "finishing" && compare.side === which) return qsTr("Finishing…")
        if (!info.measured) return qsTr("Not measured yet")
        let text = qsTr("Measured %1 s").arg(Math.round(info.seconds || 0))
        if (info.stoppedEarly) text += qsTr(" (stopped early)")
        if (!info.presentMon) text += qsTr(" · no PresentMon")
        return text
    }
    // Up to three biggest changes with a better side, for the summary line.
    function highlights() {
        const out = []
        for (const row of rows) {
            if (!row.comparable || row.better === "neutral" || !row.verdict) continue
            const v = row.verdict[stat]
            if (!v) continue
            const base = row.original[stat]
            const rel = base ? Math.abs(row.delta[stat] / base) : 0
            out.push({ row: row, v: v, rel: rel })
        }
        out.sort((a, b) => b.rel - a.rel)
        return out.slice(0, 3)
    }

    // Lazy, as FullscreenBackground: the platform dialog loads only when used.
    property string picking: ""
    Loader {
        id: picker
        active: false
        onLoaded: item.open()
        sourceComponent: Component {
            FileDialog {
                title: panel.picking === "presentmon" ? qsTr("Choose PresentMon.exe") : qsTr("Choose the original veyra_qml_ui.exe")
                nameFilters: [qsTr("Programs (*.exe)")]
                onAccepted: {
                    if (panel.picking === "presentmon") panel.compare.setPresentMonUrl(selectedFile)
                    else panel.compare.setOriginalExeUrl(selectedFile)
                    picker.active = false
                }
                onRejected: picker.active = false
            }
        }
    }
    function pick(what) {
        picking = what
        if (picker.active && picker.item) picker.item.open()
        else picker.active = true
    }

    VH1 { text: qsTr("Compare with original Veyra") }
    Text {
        Layout.fillWidth: true
        text: qsTr("Measure the original Veyra and this build on the same picture, one after the other, and see the difference side by side. It only reads: no driver, clock, capture or picture setting is changed. The picture quality section compares a paused frame from both apps. For the real delay from your controller to the screen, use the slow-motion delay test at the bottom of this page.")
        color: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsBody
        wrapMode: Text.WordWrap
    }

    VGroup {
        VRow {
            objectName: "compare-original-exe"
            label: qsTr("Original Veyra")
            hint: !panel.compare ? qsTr("Not available in this build")
                  : panel.compare.originalExe.length === 0 ? qsTr("Choose veyra_qml_ui.exe from the original install")
                  : panel.compare.originalExeValid ? panel.compare.originalExe
                  : qsTr("Not usable: %1 (missing, or this same program)").arg(panel.compare.originalExe)
            hintColor: panel.compare && panel.compare.originalExe.length > 0 && !panel.compare.originalExeValid ? Theme.warn : Theme.t3
            VButton {
                objectName: "compare-browse-original"
                text: qsTr("Browse…")
                enabled: !!panel.compare && !panel.busy
                onClicked: panel.pick("original")
            }
        }
        VRow {
            label: qsTr("Measure for")
            hint: qsTr("Each side runs this long")
            VSeg {
                objectName: "compare-seconds"
                options: [{ id: "30", label: "30 s" }, { id: "60", label: "60 s" }, { id: "120", label: "2 min" }, { id: "300", label: "5 min" }]
                current: panel.compare ? String(panel.compare.seconds) : "60"
                enabled: !panel.busy
                onPicked: id => { if (panel.compare) panel.compare.seconds = Number(id) }
            }
        }
        VRow {
            label: qsTr("Start delay")
            hint: qsTr("Time to switch to the measured window. A picture behind this page presents differently.")
            VSeg {
                objectName: "compare-delay"
                options: [{ id: "0", label: qsTr("None") }, { id: "5", label: "5 s" }, { id: "10", label: "10 s" }, { id: "20", label: "20 s" }]
                current: panel.compare ? String(panel.compare.startDelay) : "10"
                enabled: !panel.busy
                onPicked: id => { if (panel.compare) panel.compare.startDelay = Number(id) }
            }
        }
        VRow {
            objectName: "compare-presentmon"
            label: qsTr("PresentMon")
            hint: panel.compare && panel.compare.presentMonFound.length > 0 ? panel.compare.presentMonFound
                  : qsTr("Not found. Frame interval and display latency need Intel's free PresentMon; without it only CPU, memory and GPU load are compared.")
            hintColor: panel.compare && panel.compare.presentMonFound.length > 0 ? Theme.t3 : Theme.warn
            // VRow's slot stacks its children; several buttons share one Row.
            Row {
                spacing: 8
                VButton {
                    visible: !panel.compare || panel.compare.presentMonFound.length === 0
                    ghost: true
                    text: qsTr("Get it")
                    onClicked: Qt.openUrlExternally("https://github.com/GameTechDev/PresentMon/releases")
                }
                VButton {
                    text: qsTr("Browse…")
                    enabled: !!panel.compare && !panel.busy
                    onClicked: panel.pick("presentmon")
                }
            }
        }
        VRow {
            label: qsTr("GPU sampling")
            hint: qsTr("nvidia-smi, query only, once a second")
            VTag {
                text: panel.compare && panel.compare.nvidiaSmiAvailable ? qsTr("Found") : qsTr("Not found")
                kind: panel.compare && panel.compare.nvidiaSmiAvailable ? "ok" : "warn"
            }
        }
    }

    VGroup {
        VRow {
            objectName: "compare-step-original"
            label: qsTr("1 · Original Veyra")
            hint: panel.sideStatus(panel.original, "original")
            hintColor: panel.original.measured ? Theme.ok : Theme.t3
            Row {
                spacing: 8
                VButton {
                    objectName: "compare-open-original"
                    text: panel.compare && panel.compare.originalRunning ? qsTr("Running") : qsTr("Open original")
                    enabled: !!panel.compare && panel.compare.originalExeValid && !panel.compare.originalRunning && !panel.busy
                    onClicked: panel.compare.launchOriginal()
                }
                VButton {
                    objectName: "compare-measure-original"
                    primary: true
                    text: panel.original.measured ? qsTr("Measure again") : qsTr("Measure")
                    enabled: !!panel.compare && panel.compare.originalRunning && !panel.busy
                    onClicked: panel.compare.measureOriginal()
                }
            }
        }
        VRow {
            objectName: "compare-step-fork"
            label: qsTr("2 · This build")
            hint: panel.sideStatus(panel.fork, "fork")
            hintColor: panel.fork.measured ? Theme.ok : Theme.t3
            VButton {
                objectName: "compare-measure-fork"
                primary: true
                text: panel.fork.measured ? qsTr("Measure again") : qsTr("Measure this build")
                enabled: !!panel.compare && !panel.busy
                onClicked: panel.compare.measureThisBuild()
            }
        }
        // Progress while a side runs.
        ColumnLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 6
            spacing: 6
            visible: panel.busy
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: panel.compare && panel.compare.side === "original" ? qsTr("Original Veyra") : qsTr("This build")
                    color: Theme.t1
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsBody
                    font.weight: Font.Medium
                }
                VButton {
                    objectName: "compare-stop"
                    text: panel.state === "countdown" ? qsTr("Cancel") : qsTr("Stop")
                    enabled: panel.state === "countdown" || panel.state === "collecting"
                    onClicked: panel.compare.stop()
                }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 6
                radius: 3
                color: Theme.tint(0.08)
                Rectangle {
                    height: parent.height
                    radius: 3
                    color: Theme.accent
                    width: !panel.compare || panel.state !== "collecting" ? 0
                           : parent.width * Math.min(1, panel.compare.elapsedSeconds / Math.max(1, panel.compare.seconds))
                    Behavior on width { NumberAnimation { duration: Theme.d(300) } }
                }
            }
        }
    }
    Text {
        objectName: "compare-message"
        Layout.fillWidth: true
        visible: !!panel.compare && panel.compare.message.length > 0
        text: panel.compare ? panel.compare.message : ""
        color: panel.compare && panel.compare.messageIsError ? Theme.warn : Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("For a fair result use the same input, picture settings and window or fullscreen on both, with the picture moving. Only one app can open the capture card: stop the capture in one Veyra before opening it in the other. GPU numbers cover the whole graphics card, so close the other Veyra while measuring.")
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }

    // --- results -----------------------------------------------------------
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 8
        VH2 { text: qsTr("Results"); Layout.fillWidth: true }
        VSeg {
            objectName: "compare-stat"
            visible: panel.canCompare
            options: [{ id: "p50", label: qsTr("Median") }, { id: "mean", label: qsTr("Mean") }, { id: "p95", label: "P95" }, { id: "p99", label: "P99" }]
            current: panel.stat
            onPicked: id => panel.stat = id
        }
    }
    Text {
        objectName: "compare-empty"
        Layout.fillWidth: true
        visible: !panel.canCompare
        text: !panel.original.measured && !panel.fork.measured ? qsTr("Measure both sides to see the comparison here.")
              : !panel.original.measured ? qsTr("This build is measured. Measure the original Veyra to compare.")
              : qsTr("The original is measured. Measure this build to compare.")
        color: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsBody
        wrapMode: Text.WordWrap
    }
    // Summary: the largest changes that have a better side.
    VGroup {
        objectName: "compare-summary"
        visible: panel.canCompare
        Repeater {
            model: panel.canCompare ? panel.highlights() : []
            delegate: VRow {
                required property var modelData
                label: modelData.row.label
                hint: modelData.v < 0 ? qsTr("Better in this build") : qsTr("Worse in this build")
                hintColor: panel.verdictColor(modelData.v)
                value: panel.signed(modelData.row.delta[panel.stat], modelData.row.unit)
                       + panel.percent(modelData.row.delta[panel.stat], modelData.row.original[panel.stat])
            }
        }
        VRow {
            visible: panel.highlights().length === 0
            label: qsTr("No clear difference")
            hint: qsTr("Every change is within the noise floor (0.5% or the unit's smallest step).")
        }
    }
    // The table: every metric, original / this build / change.
    Rectangle {
        objectName: "compare-table"
        visible: panel.canCompare
        Layout.fillWidth: true
        implicitHeight: table.implicitHeight + 16
        radius: Theme.rCard
        color: Theme.card2
        border.width: 1
        border.color: Theme.stroke
        ColumnLayout {
            id: table
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8
            spacing: 0
            component Cell: Text {
                property bool head: false
                Layout.preferredWidth: 112
                horizontalAlignment: Text.AlignRight
                color: head ? Theme.t3 : Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: head ? Theme.fsEyebrow : Theme.fsSmall
                font.weight: head ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 6
                Cell { head: true; text: qsTr("METRIC"); horizontalAlignment: Text.AlignLeft; Layout.fillWidth: true; Layout.preferredWidth: -1 }
                Cell { head: true; text: qsTr("ORIGINAL") }
                Cell { head: true; text: qsTr("THIS BUILD") }
                Cell { head: true; text: qsTr("CHANGE"); Layout.preferredWidth: 140 }
            }
            Repeater {
                model: panel.rows
                delegate: Rectangle {
                    id: line
                    required property var modelData
                    required property int index
                    readonly property var row: modelData
                    readonly property int v: row.comparable && row.verdict ? row.verdict[panel.stat] : 0
                    Layout.fillWidth: true
                    implicitHeight: lineRow.implicitHeight + 10
                    radius: 6
                    color: index % 2 === 0 ? Theme.tint(0.03) : "transparent"
                    RowLayout {
                        id: lineRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        Cell {
                            text: line.row.label
                            horizontalAlignment: Text.AlignLeft
                            Layout.fillWidth: true
                            Layout.preferredWidth: -1
                            color: line.row.comparable ? Theme.t1 : Theme.t3
                        }
                        Cell { text: line.row.original.samples ? panel.fmt(line.row.original[panel.stat], line.row.unit) : "—"; color: Theme.t2 }
                        Cell { text: line.row.fork.samples ? panel.fmt(line.row.fork[panel.stat], line.row.unit) : "—" }
                        Cell {
                            Layout.preferredWidth: 140
                            text: line.row.comparable ? panel.signed(line.row.delta[panel.stat], line.row.unit) + panel.percent(line.row.delta[panel.stat], line.row.original[panel.stat])
                                                      : qsTr("no data")
                            color: line.row.comparable ? panel.verdictColor(line.v) : Theme.t3
                            font.weight: line.v !== 0 ? Font.DemiBold : Font.Normal
                        }
                    }
                }
            }
        }
    }
    Text {
        Layout.fillWidth: true
        visible: panel.canCompare
        text: qsTr("Change is this build minus the original. Green is better, red is worse; clocks and frame interval have no better side. PresentMon display times are Windows estimates, not a camera or photodetector reading.")
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
    Flow {
        Layout.fillWidth: true
        spacing: 8
        VButton {
            objectName: "compare-open-report"
            text: qsTr("Open report")
            enabled: panel.canCompare
            onClicked: panel.compare.openReport()
        }
        VButton {
            text: qsTr("Open folder")
            enabled: !!panel.compare
            onClicked: panel.compare.openFolder()
        }
        VButton {
            text: qsTr("Copy full-report command")
            tip: qsTr("tools/measurement_harness/harness.py compare-hosts for this session, with every definition")
            enabled: !!panel.compare && (panel.original.measured || panel.fork.measured)
            onClicked: panel.compare.copyHarnessCommand()
        }
        VButton {
            objectName: "compare-new"
            ghost: true
            text: qsTr("New comparison")
            enabled: !!panel.compare && !panel.busy && (panel.original.measured || panel.fork.measured)
            onClicked: panel.compare.newComparison()
        }
    }

    // --- picture quality (ImageQualityPanel.qml) -------------------------------
    ImageQualityPanel {
        Layout.fillWidth: true
        Layout.topMargin: 12
        compare: panel.compare
        quality: typeof vyImageCompare !== "undefined" ? vyImageCompare : null
    }

    // End-to-end delay for both apps from a phone slow-motion clip.
    SlowMoDelayPanel {
        objectName: "compare-slowmo"
        Layout.fillWidth: true
        Layout.topMargin: 16
        visible: !!delay
        delay: panel.compare && panel.compare.slowMo ? panel.compare.slowMo : null
        locked: panel.busy
    }
}
