// Veyra-original 5-Band Neural Depth Equalizer (mastering-EQ style vertical faders
// mapped across Model A and Model B high-impact U-Net depth stages).
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: eq
    property var bands: [] // [{ key, title, sub, value (0.5..1.5), ids }]
    property bool enabledControl: true
    signal bandLiveChanged(string key, double value)
    signal bandCommitted(string key, double value)
    signal resetAll()

    radius: Theme.rCard
    color: Theme.card
    border.width: 1
    border.color: Theme.stroke
    implicitHeight: 228

    // Local draft values while dragging so the curve animates smoothly at 60 fps
    // while live throttled updates hot-reload GPU weights right under the cursor.
    property var drafts: ({})
    property string livePendingKey: ""
    property double livePendingVal: 1.0
    Timer {
        id: eqLiveTimer
        interval: 110
        repeat: false
        onTriggered: {
            if (eq.livePendingKey.length > 0 && eq.drafts.hasOwnProperty(eq.livePendingKey)) {
                const k = eq.livePendingKey
                const v = eq.livePendingVal
                eq.livePendingKey = ""
                eq.bandLiveChanged(k, v)
            }
        }
    }
    function bandVal(b) {
        if (drafts && drafts.hasOwnProperty(b.key)) return drafts[b.key]
        return b ? Number(b.value ?? 1.0) : 1.0
    }
    function setDraft(key, val, fireLive) {
        const clamped = Math.max(0.5, Math.min(1.5, Math.round(val * 100) / 100))
        const prev = drafts.hasOwnProperty(key) ? drafts[key] : -1
        const next = Object.assign({}, drafts)
        next[key] = clamped
        drafts = next
        curveCanvas.requestPaint()
        if (fireLive && Math.abs(clamped - prev) >= 0.005) {
            livePendingKey = key
            livePendingVal = clamped
            if (!eqLiveTimer.running) eqLiveTimer.start()
        }
    }
    function commitDraft(key) {
        eqLiveTimer.stop()
        livePendingKey = ""
        if (!drafts.hasOwnProperty(key)) return
        const v = drafts[key]
        const next = Object.assign({}, drafts)
        delete next[key]
        drafts = next
        eq.bandCommitted(key, v)
        curveCanvas.requestPaint()
    }
    onBandsChanged: curveCanvas.requestPaint()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: qsTr("五段神经深度均衡器")
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
                font.weight: Font.DemiBold
            }
            Text {
                text: qsTr("按网络浅层→深层→输出分频塑形 · 拖动实时预览 · 双击单段归位")
                color: Theme.t3
                font.family: Theme.fontUi
                font.pixelSize: 11
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            VButton {
                text: qsTr("均衡归平")
                ghost: true
                fontSize: Theme.fsSmall
                enabled: eq.enabledControl
                onClicked: { eq.drafts = ({}); eq.resetAll() }
            }
        }

        // Interactive 5-column vertical mastering EQ stage
        Item {
            id: stage
            Layout.fillWidth: true
            Layout.fillHeight: true
            opacity: eq.enabledControl ? 1.0 : 0.45

            Rectangle {
                anchors.fill: parent
                radius: Theme.rCtl
                color: Theme.card2
                border.width: 1
                border.color: Theme.stroke
            }

            // Reference guide lines (+0.5 / 1.00 neutral / -0.5)
            Repeater {
                model: [
                    { frac: 0.14, label: "1.50" },
                    { frac: 0.50, label: "1.00" },
                    { frac: 0.86, label: "0.50" }
                ]
                delegate: Item {
                    required property var modelData
                    x: 8; width: stage.width - 16
                    y: stage.height * modelData.frac
                    height: 1
                    Rectangle {
                        anchors.fill: parent
                        color: modelData.frac === 0.50 ? Theme.tint(0.18) : Theme.tint(0.06)
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.bottom: parent.top
                        anchors.bottomMargin: 2
                        text: modelData.label
                        color: Theme.t3
                        font.family: Theme.fontMono
                        font.pixelSize: 9
                    }
                }
            }

            // Smooth response curve across the 5 bands
            Canvas {
                id: curveCanvas
                anchors.fill: parent
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    const list = eq.bands || []
                    if (list.length < 2) return
                    const leftPad = 42
                    const rightPad = 14
                    const usableW = Math.max(1, width - leftPad - rightPad)
                    const topY = height * 0.14
                    const botY = height * 0.86
                    const midY = height * 0.50
                    const pts = []
                    for (let i = 0; i < list.length; ++i) {
                        const x = leftPad + (i + 0.5) * (usableW / list.length)
                        const v = eq.bandVal(list[i])
                        const norm = (v - 0.5) / 1.0 // 0..1
                        const y = botY - norm * (botY - topY)
                        pts.push({ x: x, y: y })
                    }
                    // Subtle filled area between curve and neutral line
                    ctx.beginPath()
                    ctx.moveTo(pts[0].x, midY)
                    ctx.lineTo(pts[0].x, pts[0].y)
                    for (let i = 0; i < pts.length - 1; ++i) {
                        const mx = (pts[i].x + pts[i + 1].x) / 2
                        ctx.bezierCurveTo(mx, pts[i].y, mx, pts[i + 1].y, pts[i + 1].x, pts[i + 1].y)
                    }
                    ctx.lineTo(pts[pts.length - 1].x, midY)
                    ctx.closePath()
                    ctx.fillStyle = Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.light ? 0.12 : 0.16)
                    ctx.fill()

                    // Crisp glowing curve stroke
                    ctx.beginPath()
                    ctx.moveTo(pts[0].x, pts[0].y)
                    for (let i = 0; i < pts.length - 1; ++i) {
                        const mx = (pts[i].x + pts[i + 1].x) / 2
                        ctx.bezierCurveTo(mx, pts[i].y, mx, pts[i + 1].y, pts[i + 1].x, pts[i + 1].y)
                    }
                    ctx.strokeStyle = Theme.accent
                    ctx.lineWidth = 2
                    ctx.stroke()
                }
            }

            // 5 Interactive vertical faders
            Row {
                anchors.fill: parent
                anchors.leftMargin: 42
                anchors.rightMargin: 14
                Repeater {
                    model: eq.bands
                    delegate: Item {
                        id: col
                        required property var modelData
                        required property int index
                        width: parent.width / Math.max(1, (eq.bands || []).length)
                        height: parent.height
                        readonly property double curVal: eq.bandVal(modelData)
                        readonly property bool edited: Math.abs(curVal - 1.0) > 0.008
                        readonly property real topY: height * 0.14
                        readonly property real botY: height * 0.86
                        readonly property real midY: height * 0.50
                        readonly property real knobY: botY - ((curVal - 0.5) / 1.0) * (botY - topY)

                        // Recessed track rail
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: col.topY
                            width: 6
                            height: col.botY - col.topY
                            radius: 3
                            color: Theme.tint(0.10)
                        }
                        // Accent fill bar from neutral 1.00 to knobY
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: Math.min(col.midY, col.knobY)
                            width: 6
                            height: Math.max(2, Math.abs(col.knobY - col.midY))
                            radius: 3
                            color: col.edited ? Theme.accent : Theme.tint(0.28)
                        }
                        // Fader cap
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: col.knobY - height / 2
                            width: faderDrag.pressed || faderHover.hovered ? 18 : 14
                            height: faderDrag.pressed || faderHover.hovered ? 18 : 14
                            radius: width / 2
                            color: col.edited ? Theme.accent : (Theme.light ? "#FFFFFF" : Theme.card3)
                            border.width: 2
                            border.color: col.edited ? "#FFFFFF" : Theme.stroke2
                            Behavior on width { NumberAnimation { duration: 110 } }
                            Behavior on height { NumberAnimation { duration: 110 } }
                        }
                        // Live numeric pill above top line
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 3
                            text: col.curVal.toFixed(2)
                            color: col.edited ? Theme.accent : Theme.t2
                            font.family: Theme.fontMono
                            font.pixelSize: 10
                            font.weight: col.edited ? Font.DemiBold : Font.Normal
                        }
                        // Band title & subtitle below bottom line
                        Column {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: col.botY + 5
                            spacing: 0
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: col.modelData.title
                                color: col.edited ? Theme.t1 : Theme.t2
                                font.family: Theme.fontUi
                                font.pixelSize: 11
                                font.weight: col.edited ? Font.DemiBold : Font.Normal
                            }
                        }

                        HoverHandler { id: faderHover; cursorShape: Qt.SizeVerCursor; enabled: eq.enabledControl }
                        MouseArea {
                            id: faderDrag
                            anchors.fill: parent
                            enabled: eq.enabledControl
                            cursorShape: Qt.SizeVerCursor
                            function applyY(my) {
                                const frac = Math.max(0, Math.min(1, (col.botY - my) / Math.max(1, col.botY - col.topY)))
                                eq.setDraft(col.modelData.key, 0.5 + frac * 1.0, true)
                            }
                            onPressed: m => applyY(m.y)
                            onPositionChanged: m => { if (pressed) applyY(m.y) }
                            onReleased: eq.commitDraft(col.modelData.key)
                            onCanceled: eq.commitDraft(col.modelData.key)
                            onDoubleClicked: {
                                eq.setDraft(col.modelData.key, 1.0, false)
                                eq.commitDraft(col.modelData.key)
                            }
                        }
                    }
                }
            }
        }
    }
}
