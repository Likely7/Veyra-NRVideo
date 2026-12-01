// Professional-view reusable presentation component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Effects

Item {
    id: orb
    property real fraction: 0
    property bool known: false
    property string value: "—"
    property string label: ""
    property string tip: ""
    property int size: 56
    // Compact (the node page's 40px bar): no label under the ring; the
    // tooltip names the orb instead.
    property bool showLabel: true
    readonly property color tone: !known ? Theme.tint(0.25)
                                : fraction < 0.7 ? Theme.ok : fraction < 1.0 ? Theme.warn : Theme.err
    implicitWidth: Math.max(size, labelText.implicitWidth)
    implicitHeight: showLabel ? size + 4 + labelText.implicitHeight : size
    // The ring is only a few dozen pixels across. Sub-percent changes do
    // not add visible information; the numeric label retains full precision.
    readonly property real shown: Math.round(telemetry.value * 100) / 100
    VTelemetryValue {
        id: telemetry
        targetValue: orb.known ? Math.min(1, Math.max(0, orb.fraction)) : 0
        animate: orb.visible && !Theme.reduced && (!veyra.paused || (typeof vyTest !== "undefined" && vyTest.disablePausedUiIdle === true))
        duration: 600
    }
    onShownChanged: if (orb.visible) ring.requestPaint()
    onToneChanged: if (orb.visible) ring.requestPaint()
    onVisibleChanged: if (orb.visible) ring.requestPaint()
    // Layout footprint of the ring: always orb.size square, so rows of orbs
    // keep their spacing and the label sits where it always has.
    Item {
        id: ringBox
        width: orb.size; height: orb.size
        anchors.horizontalCenter: parent.horizontalCenter
    }
    // Lightweight dual-stroke halo replaces expensive CPU shadowBlur=8 on Canvas.
    readonly property real glowPad: 4
    Connections { target: Theme; function onPaletteNameChanged() { if (orb.visible) ring.requestPaint() } }
    Canvas {
        id: ring
        width: orb.size + orb.glowPad * 2; height: width
        anchors.centerIn: ringBox
        onPaint: {
            const c = getContext("2d"); c.reset()
            const r = orb.size / 2 - 4, cx = width / 2, cy = height / 2
            c.lineWidth = 5; c.lineCap = "round"
            c.strokeStyle = Theme.tint(Theme.light ? 0.11 : 0.08)
            c.beginPath(); c.arc(cx, cy, r, 0, Math.PI * 2); c.stroke()
            if (orb.shown > 0.001) {
                const startA = -Math.PI / 2, endA = startA + Math.PI * 2 * orb.shown
                c.save()
                c.globalAlpha = 0.22
                c.lineWidth = 9
                c.strokeStyle = orb.tone
                c.beginPath(); c.arc(cx, cy, r, startA, endA); c.stroke()
                c.restore()
                c.lineWidth = 5
                c.strokeStyle = orb.tone
                c.beginPath(); c.arc(cx, cy, r, startA, endA); c.stroke()
            }
        }
    }
    Text {
        anchors.centerIn: ringBox
        width: orb.size - 12
        horizontalAlignment: Text.AlignHCenter
        text: orb.value
        color: orb.known ? Theme.t1 : Theme.t3
        font.family: Theme.fontMono
        font.pixelSize: orb.size >= 50 ? 11 : 9
        font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8
    }
    Text {
        id: labelText
        visible: orb.showLabel
        anchors.top: ringBox.bottom; anchors.topMargin: 4
        anchors.horizontalCenter: parent.horizontalCenter
        text: orb.label
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: 10
    }
    HoverHandler { id: orbHover }
    ToolTip.visible: orbHover.hovered && (orb.tip.length > 0 || !orb.showLabel)
    ToolTip.text: (orb.showLabel ? "" : orb.label + "：") + orb.tip
}
