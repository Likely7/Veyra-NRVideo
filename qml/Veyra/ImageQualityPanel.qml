// Settings -> Compare with original -> Picture quality. Grabs the same paused
// frame from the original Veyra and from this build off the screen and shows
// the two pictures: numbers, a swipe divider, a synced pixel magnifier and a
// difference heatmap. `quality` is the ImageQualityCompare object
// (ImageQualityCompare.h, context property vyImageCompare); `compare` is the
// page's VersionCompare, which owns the session folder and the original's path.
import QtQuick
import QtQuick.Layouts
import QtQuick.Window

ColumnLayout {
    id: iq
    objectName: "image-quality"
    property var compare: null
    property var quality: null
    readonly property string state: quality ? quality.state : "idle"
    readonly property bool busy: state !== "idle"
    readonly property bool perfBusy: !!compare && compare.state !== "idle"
    readonly property var original: quality ? (quality.original || ({})) : ({})
    readonly property var fork: quality ? (quality.fork || ({})) : ({})
    readonly property var sim: quality ? (quality.similarity || ({})) : ({})
    readonly property var rows: quality ? (quality.results || []) : []
    readonly property bool ready: !!sim.available
    readonly property int imageWidth: sim.width || 16
    readonly property int imageHeight: sim.height || 9
    // Viewer state: swipe | difference, divider position, magnifier centre (0..1).
    property string view: "swipe"
    property real split: 0.5
    property real focusX: 0.5
    property real focusY: 0.5
    property bool pinned: false
    property int zoom: 2
    spacing: 12
    Layout.fillWidth: true

    // The pictures belong to the performance comparison's session folder.
    Binding {
        target: iq.quality
        property: "sessionFolder"
        value: iq.compare ? iq.compare.sessionFolder : ""
        when: !!iq.quality && !!iq.compare
    }

    function fmt(value, digits, unit) {
        if (value === undefined || value === null || isNaN(value)) return "—"
        return Number(value).toFixed(digits) + (unit ? (unit === "%" ? "%" : " " + unit) : "")
    }
    function digitsFor(value) { const a = Math.abs(value); return a >= 1000 ? 0 : a >= 100 ? 1 : 2 }
    function signed(value, unit) {
        if (value === undefined || value === null || isNaN(value)) return "—"
        return (value > 0 ? "+" : value < 0 ? "−" : "±") + fmt(Math.abs(value), digitsFor(value), unit)
    }
    function percent(delta, base) {
        if (!base || Math.abs(base) < 1e-9) return ""
        const p = delta / Math.abs(base) * 100
        return " (" + (p > 0 ? "+" : p < 0 ? "−" : "±") + Math.abs(p).toFixed(Math.abs(p) < 10 ? 1 : 0) + "%)"
    }
    function verdictColor(v) { return v < 0 ? Theme.ok : v > 0 ? Theme.err : Theme.t2 }
    function ssimHint(value) {
        if (value === undefined || value === null) return ""
        return value >= 0.99 ? qsTr("Practically the same picture")
             : value >= 0.95 ? qsTr("Small differences, mostly fine detail")
             : value >= 0.85 ? qsTr("Visible differences")
             : qsTr("Very different: probably not the same frame")
    }
    function sideStatus(info, which) {
        if (quality && quality.side === which) {
            if (state === "countdown") return qsTr("Grabbing in %1 s · bring the video to the front now").arg(quality.countdownSeconds)
            if (state === "capturing") return qsTr("Grabbing the picture…")
            if (state === "analyzing") return qsTr("Comparing the pictures…")
        }
        if (!info.captured) return qsTr("Not grabbed yet")
        let text = qsTr("Grabbed %1 × %2").arg(info.width).arg(info.height)
        if (info.hdr) text += qsTr(" · HDR desktop")
        if (!info.steady) text += qsTr(" · picture was moving")
        return text
    }
    function setFocus(x, y) {
        focusX = Math.max(0, Math.min(1, x))
        focusY = Math.max(0, Math.min(1, y))
    }
    function session() { return compare && compare.prepareSession ? compare.prepareSession() : (compare ? compare.sessionFolder : "") }

    VH2 { text: qsTr("Picture quality"); Layout.topMargin: 8 }
    Text {
        Layout.fillWidth: true
        text: qsTr("Grab the same paused game frame from the original Veyra and from this build, straight from the screen, and compare the two pictures pixel by pixel.")
        color: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsBody
        wrapMode: Text.WordWrap
    }

    VGroup {
        VRow {
            objectName: "iq-step-original"
            label: qsTr("1 · Original picture")
            hint: iq.sideStatus(iq.original, "original")
            hintColor: iq.original.captured ? (iq.original.steady ? Theme.ok : Theme.warn) : Theme.t3
            VButton {
                objectName: "iq-grab-original"
                primary: true
                text: iq.original.captured ? qsTr("Grab again") : qsTr("Grab original")
                tip: qsTr("Needs the original Veyra running with the paused game in its window")
                enabled: !!iq.quality && !!iq.compare && iq.compare.originalExeValid && iq.compare.originalRunning && !iq.busy && !iq.perfBusy
                onClicked: iq.quality.captureOriginal(iq.compare.originalExe, iq.compare.startDelay, iq.session())
            }
        }
        VRow {
            objectName: "iq-step-fork"
            label: qsTr("2 · This build's picture")
            hint: iq.sideStatus(iq.fork, "fork")
            hintColor: iq.fork.captured ? (iq.fork.steady ? Theme.ok : Theme.warn) : Theme.t3
            VButton {
                objectName: "iq-grab-fork"
                primary: true
                text: iq.fork.captured ? qsTr("Grab again") : qsTr("Grab this build")
                tip: qsTr("Close Settings during the countdown so the video is what gets grabbed")
                enabled: !!iq.quality && !iq.busy && !iq.perfBusy
                onClicked: iq.quality.captureThisBuild(iq.compare ? iq.compare.startDelay : 10, iq.session())
            }
        }
        VRow {
            objectName: "iq-progress"
            visible: iq.busy
            label: iq.quality && iq.quality.side === "original" ? qsTr("Original picture") : qsTr("This build's picture")
            hint: iq.state === "countdown" ? qsTr("Starting in %1 s").arg(iq.quality.countdownSeconds)
                  : iq.state === "capturing" ? qsTr("Reading the screen") : qsTr("Aligning and measuring")
            VButton {
                objectName: "iq-cancel"
                text: qsTr("Cancel")
                enabled: iq.state === "countdown"
                onClicked: iq.quality.cancel()
            }
        }
    }
    Text {
        objectName: "iq-message"
        Layout.fillWidth: true
        visible: !!iq.quality && iq.quality.message.length > 0
        text: iq.quality ? iq.quality.message : ""
        color: iq.quality && iq.quality.messageIsError ? Theme.warn : Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("Pause the game first, so both apps show the very same frame. Use the same preset and fullscreen on both. Only one app can use the capture card: grab the original, close it, start the capture here and grab this build. The start delay above gives you time to bring the video to the front; the mouse pointer is left out of the picture.")
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
    Text {
        objectName: "iq-empty"
        Layout.fillWidth: true
        visible: !iq.ready
        text: !iq.original.captured && !iq.fork.captured ? qsTr("Grab both pictures to compare them here.")
              : !iq.original.captured ? qsTr("This build's picture is grabbed. Grab the original on the same paused frame.")
              : !iq.fork.captured ? qsTr("The original's picture is grabbed. Grab this build on the same paused frame.")
              : qsTr("Both pictures are grabbed but could not be compared. Grab one again.")
        color: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsBody
        wrapMode: Text.WordWrap
    }

    // --- similarity -----------------------------------------------------------
    VGroup {
        objectName: "iq-summary"
        visible: iq.ready
        VRow {
            objectName: "iq-ssim"
            label: qsTr("Similarity (SSIM)")
            hint: iq.ssimHint(iq.sim.ssim)
            hintColor: iq.sim.ssim >= 0.95 ? Theme.t3 : Theme.warn
            value: iq.fmt(iq.sim.ssim, 4, "")
        }
        VRow {
            objectName: "iq-psnr"
            label: qsTr("PSNR (luma)")
            hint: qsTr("Higher is closer. Above about 40 dB differences are hard to see.")
            value: iq.sim.psnrY === undefined || iq.sim.psnrY === null ? qsTr("Identical") : iq.fmt(iq.sim.psnrY, 1, "dB")
        }
        VRow {
            label: qsTr("Changed pixels")
            hint: qsTr("Brightness moved by more than 3 of 255 levels. Biggest change: %1 levels").arg(iq.fmt(iq.sim.maxLumaDiff, 0, ""))
            value: iq.fmt(iq.sim.changedPercent, 1, "%")
        }
        VRow {
            objectName: "iq-alignment"
            label: qsTr("Alignment")
            hint: (iq.sim.aligned ? qsTr("Compared at %1 × %2").arg(iq.sim.width).arg(iq.sim.height)
                                  : qsTr("The pictures do not line up: not the same frame?"))
                  + (iq.sim.resized ? qsTr(" · sizes differed, scaled to match") : "")
            hintColor: iq.sim.aligned ? Theme.t3 : Theme.warn
            // This build's picture sits shiftX right and shiftY down of the original's.
            value: iq.sim.shiftX || iq.sim.shiftY ? qsTr("offset %1, %2 px").arg(iq.sim.shiftX).arg(iq.sim.shiftY) : qsTr("exact")
        }
    }

    // --- per-picture numbers, as the performance table ------------------------
    Rectangle {
        objectName: "iq-table"
        visible: iq.ready && iq.rows.length > 0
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
                Layout.preferredWidth: 104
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
                Cell { head: true; text: qsTr("PICTURE"); horizontalAlignment: Text.AlignLeft; Layout.fillWidth: true; Layout.preferredWidth: -1 }
                Cell { head: true; text: qsTr("ORIGINAL") }
                Cell { head: true; text: qsTr("THIS BUILD") }
                Cell { head: true; text: qsTr("CHANGE"); Layout.preferredWidth: 140 }
            }
            Repeater {
                model: iq.rows
                delegate: Rectangle {
                    id: line
                    required property var modelData
                    required property int index
                    readonly property var row: modelData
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
                        }
                        Cell { text: iq.fmt(line.row.original, iq.digitsFor(line.row.original), line.row.unit); color: Theme.t2 }
                        Cell { text: iq.fmt(line.row.fork, iq.digitsFor(line.row.fork), line.row.unit) }
                        Cell {
                            Layout.preferredWidth: 140
                            text: iq.signed(line.row.delta, line.row.unit) + iq.percent(line.row.delta, line.row.original)
                            color: iq.verdictColor(line.row.verdict)
                            font.weight: line.row.verdict !== 0 ? Font.DemiBold : Font.Normal
                        }
                    }
                }
            }
        }
    }
    Repeater {
        model: iq.quality && iq.quality.notes ? iq.quality.notes : []
        delegate: Text {
            required property string modelData
            Layout.fillWidth: true
            text: "• " + modelData
            color: Theme.warn
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsSmall
            wrapMode: Text.WordWrap
        }
    }
    Text {
        Layout.fillWidth: true
        visible: iq.ready
        text: qsTr("These are proxies, not perceived quality. SSIM and PSNR say how alike the two pictures are, not which looks better. Sharpness also rises with over-sharpening and halos, and the noise estimate counts fine texture as noise, so judge with your eyes in the viewer below. Green is better in this build, red is worse; a change smaller than 2% or than the frame-to-frame wobble of either grab counts as the same.")
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }

    // --- viewer ---------------------------------------------------------------
    RowLayout {
        Layout.fillWidth: true
        visible: iq.ready
        spacing: 8
        VSeg {
            objectName: "iq-view"
            options: [{ id: "swipe", label: qsTr("Swipe") }, { id: "difference", label: qsTr("Difference") }]
            current: iq.view
            onPicked: id => iq.view = id
        }
        Item { Layout.fillWidth: true }
        VSeg {
            objectName: "iq-zoom"
            options: [{ id: "1", label: "1:1" }, { id: "2", label: "2×" }, { id: "4", label: "4×" }, { id: "8", label: "8×" }]
            current: String(iq.zoom)
            onPicked: id => iq.zoom = Number(id)
        }
    }
    Rectangle {
        id: viewer
        objectName: "iq-viewer"
        visible: iq.ready
        Layout.fillWidth: true
        Layout.preferredHeight: width * iq.imageHeight / iq.imageWidth
        color: Theme.videoBlack
        radius: 6
        clip: true
        activeFocusOnTab: true
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Picture divider")
        Keys.onLeftPressed: iq.split = Math.max(0, iq.split - 0.05)
        Keys.onRightPressed: iq.split = Math.min(1, iq.split + 0.05)

        Image {
            id: forkPicture
            anchors.fill: parent
            visible: iq.view === "swipe"
            source: iq.ready && iq.quality ? iq.quality.forkImage : ""
            asynchronous: true
            mipmap: true
            fillMode: Image.Stretch
        }
        Item {
            visible: iq.view === "swipe"
            width: parent.width * iq.split
            height: parent.height
            clip: true
            Image {
                width: viewer.width
                height: viewer.height
                source: iq.ready && iq.quality ? iq.quality.originalImage : ""
                asynchronous: true
                mipmap: true
                fillMode: Image.Stretch
            }
        }
        Image {
            anchors.fill: parent
            visible: iq.view === "difference"
            source: iq.ready && iq.view === "difference" && iq.quality ? iq.quality.differenceImage : ""
            asynchronous: true
            mipmap: true
            fillMode: Image.Stretch
        }
        // The divider and its grip.
        Rectangle {
            visible: iq.view === "swipe"
            x: Math.round(parent.width * iq.split) - 1
            width: 2
            height: parent.height
            color: "#FFFFFF"
            opacity: 0.9
            Rectangle {
                anchors.centerIn: parent
                width: 26
                height: 26
                radius: 13
                color: "#FFFFFF"
                Text {
                    anchors.centerIn: parent
                    text: "‹ ›"
                    color: "#000000"
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsSmall
                    font.weight: Font.DemiBold
                }
            }
        }
        // The region the magnifier shows.
        Rectangle {
            readonly property real scaleToView: viewer.width / iq.imageWidth
            readonly property real pixelWidth: magnifier.paneWidth / (iq.zoom / Screen.devicePixelRatio)
            readonly property real pixelHeight: magnifier.paneHeight / (iq.zoom / Screen.devicePixelRatio)
            width: Math.max(4, pixelWidth * scaleToView)
            height: Math.max(4, pixelHeight * scaleToView)
            x: iq.focusX * viewer.width - width / 2
            y: iq.focusY * viewer.height - height / 2
            color: "transparent"
            border.width: 1
            border.color: iq.pinned ? Theme.accent : "#FFFFFF"
        }
        component Badge: Rectangle {
            property alias text: badgeText.text
            width: badgeText.implicitWidth + 12
            height: badgeText.implicitHeight + 6
            radius: 4
            color: Qt.rgba(0, 0, 0, 0.6)
            Text {
                id: badgeText
                anchors.centerIn: parent
                color: "#FFFFFF"
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsEyebrow
                font.weight: Font.DemiBold
            }
        }
        Badge { x: 8; y: 8; visible: iq.view === "swipe"; text: qsTr("ORIGINAL") }
        Badge { anchors.right: parent.right; anchors.rightMargin: 8; y: 8; visible: iq.view === "swipe"; text: qsTr("THIS BUILD") }
        Badge { x: 8; y: 8; visible: iq.view === "difference"; text: qsTr("DIFFERENCE · dark = same, bright = changed") }
        MouseArea {
            id: viewerMouse
            objectName: "iq-viewer-mouse"
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: iq.view === "swipe" ? Qt.SplitHCursor : Qt.CrossCursor
            property real pressX: 0
            property bool dragged: false
            onPressed: mouse => { pressX = mouse.x; dragged = false; viewer.forceActiveFocus() }
            onPositionChanged: mouse => {
                if (pressed && iq.view === "swipe") {
                    if (Math.abs(mouse.x - pressX) > 3) dragged = true
                    if (dragged) iq.split = Math.max(0, Math.min(1, mouse.x / width))
                } else if (!pressed && !iq.pinned) {
                    iq.setFocus(mouse.x / width, mouse.y / height)
                }
            }
            onClicked: mouse => {
                if (dragged) return
                iq.pinned = true
                iq.setFocus(mouse.x / width, mouse.y / height)
            }
            onDoubleClicked: iq.pinned = false
        }
    }

    // Synced magnifier: the same image pixels side by side, nearest-neighbour.
    RowLayout {
        id: magnifier
        objectName: "iq-magnifier"
        visible: iq.ready
        Layout.fillWidth: true
        spacing: 8
        readonly property real paneWidth: (width - 2 * spacing) / 3
        readonly property real paneHeight: 180
        component MagnifierPane: Rectangle {
            id: pane
            property string title: ""
            property url source: ""
            Layout.fillWidth: true
            Layout.preferredHeight: magnifier.paneHeight
            color: Theme.videoBlack
            radius: 6
            clip: true
            // One image pixel = `zoom` physical pixels.
            readonly property real pixelScale: iq.zoom / Screen.devicePixelRatio
            Image {
                source: pane.source
                asynchronous: true
                smooth: false
                mipmap: false
                width: iq.imageWidth * pane.pixelScale
                height: iq.imageHeight * pane.pixelScale
                x: Math.round(pane.width / 2 - iq.focusX * width)
                y: Math.round(pane.height / 2 - iq.focusY * height)
            }
            Rectangle {
                x: 6; y: 6
                width: paneTitle.implicitWidth + 12
                height: paneTitle.implicitHeight + 6
                radius: 4
                color: Qt.rgba(0, 0, 0, 0.6)
                Text {
                    id: paneTitle
                    anchors.centerIn: parent
                    text: pane.title
                    color: "#FFFFFF"
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsEyebrow
                    font.weight: Font.DemiBold
                }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                property real lastX: 0
                property real lastY: 0
                onPressed: mouse => { lastX = mouse.x; lastY = mouse.y; iq.pinned = true }
                onPositionChanged: mouse => {
                    iq.setFocus(iq.focusX - (mouse.x - lastX) / (iq.imageWidth * pane.pixelScale),
                                iq.focusY - (mouse.y - lastY) / (iq.imageHeight * pane.pixelScale))
                    lastX = mouse.x
                    lastY = mouse.y
                }
                onWheel: wheel => {
                    const steps = [1, 2, 4, 8]
                    const i = steps.indexOf(iq.zoom)
                    iq.zoom = steps[Math.max(0, Math.min(steps.length - 1, i + (wheel.angleDelta.y > 0 ? 1 : -1)))]
                }
            }
        }
        MagnifierPane { title: qsTr("ORIGINAL"); source: iq.ready && iq.quality ? iq.quality.originalImage : "" }
        MagnifierPane { title: qsTr("THIS BUILD"); source: iq.ready && iq.quality ? iq.quality.forkImage : "" }
        MagnifierPane { title: qsTr("DIFFERENCE"); source: iq.ready && iq.quality ? iq.quality.differenceImage : "" }
    }
    Text {
        Layout.fillWidth: true
        visible: iq.ready
        text: qsTr("Drag across the picture to move the divider. Hover to move the magnifier, click to pin it there (double-click to follow the pointer again). Drag inside the magnifier to pan, scroll to zoom. 1:1 is one picture pixel per screen pixel. Pixel %1, %2.")
              .arg(Math.round(iq.focusX * iq.imageWidth)).arg(Math.round(iq.focusY * iq.imageHeight))
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
    Flow {
        Layout.fillWidth: true
        spacing: 8
        VButton {
            objectName: "iq-open-folder"
            text: qsTr("Open picture folder")
            enabled: !!iq.quality && (iq.original.captured || iq.fork.captured)
            onClicked: iq.quality.openFolder()
        }
    }
}
