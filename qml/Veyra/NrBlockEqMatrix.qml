// Original Veyra Neural Block EQ Matrix: visualizes and paints 30-70 transformer
// block weight axes as an interactive equalizer curve with Shallow/Mid/Deep macro faders.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: eqRoot
    required property var blockAxes   // filtered array of axis objects (sorted by blockIndex)
    required property int nodeIndex
    required property int modelId
    required property bool labActive
    property string metricTitle: qsTr("Block Response Strength")
    signal commitBatch(var edits)
    signal resetGroup()

    spacing: 8

    // Local draft values while brushing or dragging macro faders so UI runs at 60fps
    // and commits once atomically on pointer release.
    property var draftValues: ({})
    property int selectedIdx: -1
    property int hoveredIdx: -1
    property bool brushing: false
    property int lastBrushIdx: -1
    property double lastBrushVal: 1.0

    onBlockAxesChanged: {
        draftValues = ({})
        if (selectedIdx >= blockAxes.length) selectedIdx = blockAxes.length > 0 ? 0 : -1
        eqCanvas.requestPaint()
    }

    function valueAt(i) {
        if (i < 0 || i >= blockAxes.length) return 1.0
        const ax = blockAxes[i]
        return draftValues.hasOwnProperty(ax.id) ? draftValues[ax.id] : ax.value
    }

    function setDraft(i, val) {
        if (i < 0 || i >= blockAxes.length) return
        const ax = blockAxes[i]
        const clamped = Math.max(ax.minimum, Math.min(ax.maximum, Math.round(val * 100) / 100))
        const copy = Object.assign({}, draftValues)
        copy[ax.id] = clamped
        draftValues = copy
        eqCanvas.requestPaint()
    }

    function flushDraft() {
        const edits = []
        for (const k in draftValues) {
            if (draftValues.hasOwnProperty(k))
                edits.push({ id: Number(k), value: Number(draftValues[k]) })
        }
        draftValues = ({})
        if (edits.length > 0) eqRoot.commitBatch(edits)
    }

    function bandAverage(band) {
        const n = blockAxes.length
        if (n === 0) return 1.0
        const start = Math.floor(n * band / 3)
        const end = Math.max(start + 1, Math.floor(n * (band + 1) / 3))
        let sum = 0
        for (let i = start; i < end; ++i) sum += valueAt(i)
        return sum / (end - start)
    }

    function applyBandValue(band, targetVal, commitNow) {
        const n = blockAxes.length
        if (n === 0) return
        const start = Math.floor(n * band / 3)
        const end = Math.max(start + 1, Math.floor(n * (band + 1) / 3))
        const copy = Object.assign({}, draftValues)
        for (let i = start; i < end; ++i) {
            const ax = blockAxes[i]
            copy[ax.id] = Math.max(ax.minimum, Math.min(ax.maximum, Math.round(targetVal * 100) / 100))
        }
        draftValues = copy
        eqCanvas.requestPaint()
        if (commitNow) flushDraft()
    }

    // 3 Macro Band Faders: Shallow / Mid / Deep
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        visible: eqRoot.blockAxes.length >= 3
        Repeater {
            model: [
                { band: 0, title: qsTr("Shallow Texture"), sub: qsTr("Early Neural Blocks") },
                { band: 1, title: qsTr("Mid Structure"), sub: qsTr("Mid Neural Blocks") },
                { band: 2, title: qsTr("Deep Lighting"), sub: qsTr("Deep Neural Blocks") }
            ]
            delegate: Rectangle {
                id: bandCard
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: 62
                radius: Theme.rCtl
                color: Theme.card2
                border.width: 1
                border.color: Theme.stroke
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: bandCard.modelData.title
                            color: Theme.t1
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsSmall
                            font.weight: Font.Medium
                        }
                        Text {
                            text: bandCard.modelData.sub
                            color: Theme.t3
                            font.family: Theme.fontUi
                            font.pixelSize: 10
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: eqRoot.bandAverage(bandCard.modelData.band).toFixed(2)
                            color: Math.abs(eqRoot.bandAverage(bandCard.modelData.band) - 1.0) > 0.005 ? Theme.accent : Theme.t2
                            font.family: Theme.fontMono
                            font.pixelSize: Theme.fsSmall
                        }
                    }
                    VSlider {
                        Layout.fillWidth: true
                        valueFromModel: true
                        live: false
                        resettable: true
                        defaultValue: 1.0
                        from: eqRoot.blockAxes.length > 0 ? eqRoot.blockAxes[0].minimum : 0.0
                        to: eqRoot.blockAxes.length > 0 ? eqRoot.blockAxes[0].maximum : 2.0
                        value: eqRoot.bandAverage(bandCard.modelData.band)
                        onMoved: v => eqRoot.applyBandValue(bandCard.modelData.band, v, true)
                    }
                }
            }
        }
    }

    // Interactive EQ Bar Matrix Canvas
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 196
        radius: Theme.rCard
        color: Theme.card2
        border.width: 1
        border.color: Theme.stroke

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    text: eqRoot.metricTitle + qsTr(" · Drag to paint the curve")
                    color: Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsSmall
                }
                Item { Layout.fillWidth: true }
                Text {
                    readonly property int activeIdx: eqRoot.hoveredIdx >= 0 ? eqRoot.hoveredIdx : eqRoot.selectedIdx
                    text: activeIdx >= 0 && activeIdx < eqRoot.blockAxes.length
                          ? eqRoot.blockAxes[activeIdx].label + "  " + eqRoot.valueAt(activeIdx).toFixed(2)
                          : qsTr("%1 neural blocks").arg(eqRoot.blockAxes.length)
                    color: activeIdx >= 0 ? Theme.accent : Theme.t3
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.fsSmall
                }
                VButton {
                    text: qsTr("Zero Group")
                    ghost: true
                    fontSize: Theme.fsSmall
                    onClicked: eqRoot.resetGroup()
                }
            }

            Item {
                id: plotArea
                Layout.fillWidth: true
                Layout.fillHeight: true

                Canvas {
                    id: eqCanvas
                    anchors.fill: parent
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        const axes = eqRoot.blockAxes
                        const n = axes ? axes.length : 0
                        if (n === 0 || width <= 4 || height <= 4) return

                        const minV = axes[0].minimum
                        const maxV = axes[0].maximum
                        const span = Math.max(0.01, maxV - minV)
                        const neutral = axes[0].neutral
                        const yOf = v => height - ((v - minV) / span) * (height - 16) - 8
                        const neutralY = yOf(neutral)

                        // Subtle horizontal grid lines (max / neutral / min)
                        ctx.lineWidth = 1
                        ctx.strokeStyle = Theme.light ? "rgba(0,0,0,0.07)" : "rgba(255,255,255,0.07)"
                        for (const gv of [minV, (minV + neutral) * 0.5, (maxV + neutral) * 0.5, maxV]) {
                            const gy = Math.round(yOf(gv)) + 0.5
                            ctx.beginPath(); ctx.moveTo(0, gy); ctx.lineTo(width, gy); ctx.stroke()
                        }
                        // Neutral centerline
                        ctx.strokeStyle = Theme.light ? "rgba(0,0,0,0.22)" : "rgba(255,255,255,0.24)"
                        ctx.beginPath()
                        ctx.moveTo(0, Math.round(neutralY) + 0.5)
                        ctx.lineTo(width, Math.round(neutralY) + 0.5)
                        ctx.stroke()

                        // Shallow / Mid / Deep band dividers
                        ctx.strokeStyle = Theme.light ? "rgba(0,0,0,0.08)" : "rgba(255,255,255,0.08)"
                        for (const frac of [1 / 3, 2 / 3]) {
                            const gx = Math.round(width * frac) + 0.5
                            ctx.beginPath(); ctx.moveTo(gx, 4); ctx.lineTo(gx, height - 4); ctx.stroke()
                        }

                        const step = width / n
                        const barW = Math.max(2, step - (n > 45 ? 1.5 : 3))

                        // Draw vertical EQ bars
                        for (let i = 0; i < n; ++i) {
                            const v = eqRoot.valueAt(i)
                            const by = yOf(v)
                            const bx = i * step + (step - barW) * 0.5
                            const edited = Math.abs(v - neutral) > 0.004
                            const active = (i === eqRoot.hoveredIdx || i === eqRoot.selectedIdx)
                            const top = Math.min(neutralY, by)
                            const h = Math.max(2, Math.abs(by - neutralY))

                            if (active) {
                                ctx.fillStyle = Theme.light ? "rgba(0,0,0,0.06)" : "rgba(255,255,255,0.08)"
                                ctx.fillRect(i * step, 0, step, height)
                            }
                            if (edited) {
                                ctx.fillStyle = v >= neutral ? Theme.accent : Theme.warn
                            } else {
                                ctx.fillStyle = Theme.light ? "rgba(0,0,0,0.18)" : "rgba(255,255,255,0.18)"
                            }
                            ctx.fillRect(bx, top, barW, h)

                            // Cap dot for edited/selected bars
                            if (edited || active) {
                                ctx.fillStyle = active ? Theme.t1 : (v >= neutral ? Theme.accent : Theme.warn)
                                ctx.fillRect(bx, by - 1.5, barW, 3)
                            }
                        }

                        // Smooth curve overlay linking bar peaks
                        ctx.beginPath()
                        ctx.lineWidth = 1.6
                        ctx.strokeStyle = Theme.accent
                        for (let i = 0; i < n; ++i) {
                            const cx = i * step + step * 0.5
                            const cy = yOf(eqRoot.valueAt(i))
                            if (i === 0) ctx.moveTo(cx, cy)
                            else ctx.lineTo(cx, cy)
                        }
                        ctx.stroke()
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    function indexForX(mx) {
                        const n = eqRoot.blockAxes.length
                        if (n <= 0 || width <= 0) return -1
                        return Math.max(0, Math.min(n - 1, Math.floor(mx / width * n)))
                    }
                    function valueForY(my) {
                        const axes = eqRoot.blockAxes
                        if (!axes || axes.length === 0 || height <= 16) return 1.0
                        const minV = axes[0].minimum
                        const maxV = axes[0].maximum
                        const frac = Math.max(0, Math.min(1, (height - 8 - my) / (height - 16)))
                        return minV + frac * (maxV - minV)
                    }
                    function paintTo(idx, val) {
                        if (idx < 0) return
                        if (eqRoot.lastBrushIdx >= 0 && Math.abs(idx - eqRoot.lastBrushIdx) > 1) {
                            const lo = Math.min(idx, eqRoot.lastBrushIdx)
                            const hi = Math.max(idx, eqRoot.lastBrushIdx)
                            for (let k = lo; k <= hi; ++k) {
                                const t = (k - eqRoot.lastBrushIdx) / (idx - eqRoot.lastBrushIdx)
                                eqRoot.setDraft(k, eqRoot.lastBrushVal + t * (val - eqRoot.lastBrushVal))
                            }
                        } else {
                            eqRoot.setDraft(idx, val)
                        }
                        eqRoot.lastBrushIdx = idx
                        eqRoot.lastBrushVal = val
                        eqRoot.selectedIdx = idx
                    }
                    onPressed: mouse => {
                        const idx = indexForX(mouse.x)
                        if (idx < 0) return
                        if (mouse.button === Qt.RightButton) {
                            // Right-click resets the clicked block to neutral.
                            const ax = eqRoot.blockAxes[idx]
                            eqRoot.selectedIdx = idx
                            eqRoot.commitBatch([{ id: ax.id, value: ax.neutral }])
                            return
                        }
                        eqRoot.brushing = true
                        eqRoot.lastBrushIdx = -1
                        paintTo(idx, valueForY(mouse.y))
                    }
                    onPositionChanged: mouse => {
                        const idx = indexForX(mouse.x)
                        eqRoot.hoveredIdx = idx
                        if (eqRoot.brushing && (mouse.buttons & Qt.LeftButton)) {
                            paintTo(idx, valueForY(mouse.y))
                        } else {
                            eqCanvas.requestPaint()
                        }
                    }
                    onReleased: mouse => {
                        if (eqRoot.brushing) {
                            eqRoot.brushing = false
                            eqRoot.lastBrushIdx = -1
                            eqRoot.flushDraft()
                        }
                    }
                    onExited: {
                        eqRoot.hoveredIdx = -1
                        eqCanvas.requestPaint()
                    }
                }
            }
        }
    }

    // Selected single block precision control
    Rectangle {
        Layout.fillWidth: true
        visible: eqRoot.selectedIdx >= 0 && eqRoot.selectedIdx < eqRoot.blockAxes.length
        implicitHeight: 46
        radius: Theme.rCtl
        color: Theme.card2
        border.width: 1
        border.color: Theme.stroke
        readonly property var sel: visible ? eqRoot.blockAxes[eqRoot.selectedIdx] : null
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 10
            Text {
                text: parent.parent.sel ? parent.parent.sel.label : ""
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
            }
            Text {
                text: parent.parent.sel ? ("#" + parent.parent.sel.id) : ""
                color: Theme.t3
                font.family: Theme.fontMono
                font.pixelSize: Theme.fsSmall
            }
            Item { Layout.fillWidth: true }
            VSlider {
                implicitWidth: 180
                valueFromModel: true
                live: false
                resettable: true
                defaultValue: parent.parent.sel ? parent.parent.sel.neutral : 1.0
                from: parent.parent.sel ? parent.parent.sel.minimum : 0.0
                to: parent.parent.sel ? parent.parent.sel.maximum : 2.0
                value: parent.parent.sel ? eqRoot.valueAt(eqRoot.selectedIdx) : 1.0
                onMoved: v => {
                    if (parent.parent.sel)
                        eqRoot.commitBatch([{ id: parent.parent.sel.id, value: v }])
                }
            }
            Text {
                text: parent.parent.sel ? eqRoot.valueAt(eqRoot.selectedIdx).toFixed(2) : ""
                color: Theme.t1
                font.family: Theme.fontMono
                font.pixelSize: Theme.fsBody
                Layout.preferredWidth: 42
                horizontalAlignment: Text.AlignRight
            }
            VButton {
                text: qsTr("Reset")
                ghost: true
                fontSize: Theme.fsSmall
                onClicked: if (parent.parent.sel) eqRoot.commitBatch([{ id: parent.parent.sel.id, value: parent.parent.sel.neutral }])
            }
        }
    }
}
