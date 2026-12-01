// Standalone resizable Veyra NR Tuning Studio window: native owned window so it
// never cuts holes in the D3D12 video surface, can be dragged/resized freely, and
// replaces 200+ cramped sidebar sliders with task-focused workspaces and Block EQ.
import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Layouts
import "EffectSupport.js" as Support

Window {
    id: win
    objectName: "nrTuningWindow"
    required property Window owner
    property bool pinned: false
    property int savedWidth: 900
    property int savedHeight: 680
    property int targetNodeIndex: -1
    property string activeTab: "core" // core | detail | neural
    signal pinnedToggled(bool on)
    signal sizeSaved(int w, int h)

    transientParent: owner
    flags: Qt.Tool | Qt.FramelessWindowHint | (pinned ? Qt.WindowStaysOnTopHint : 0)
    color: "transparent"
    width: Math.max(minimumWidth, Math.min(1800, savedWidth))
    height: Math.max(minimumHeight, Math.min(1400, savedHeight))
    minimumWidth: 640
    minimumHeight: 500

    property bool positioned: false
    Timer {
        id: sizeSaveTimer
        interval: 400
        onTriggered: if (win.visible) win.sizeSaved(Math.round(win.width), Math.round(win.height))
    }
    onWidthChanged: if (positioned && visible) sizeSaveTimer.restart()
    onHeightChanged: if (positioned && visible) sizeSaveTimer.restart()

    readonly property var allLayers: veyra.nrLayers || []
    readonly property var activeLayer: {
        if (!allLayers || allLayers.length === 0) return null
        const hit = allLayers.find(l => l.index === targetNodeIndex)
        return hit || allLayers[0]
    }

    function openLayer(nodeIndex, tab) {
        if (nodeIndex >= 0) targetNodeIndex = nodeIndex
        else if (allLayers.length > 0 && targetNodeIndex < 0) targetNodeIndex = allLayers[0].index
        if (tab && tab.length > 0) activeTab = tab
        if (!positioned) {
            const s = owner.screen
            const right = s ? s.virtualX + s.width : owner.x + owner.width
            const bottom = s ? s.virtualY + s.height : owner.y + owner.height
            x = Math.max(s ? s.virtualX : 0, Math.min(owner.x + Math.round((owner.width - width) / 2), right - width))
            y = Math.max(s ? s.virtualY : 0, Math.min(owner.y + Math.round((owner.height - height) / 2), bottom - height))
            positioned = true
        }
        show(); raise(); requestActivate()
    }

    onClosing: event => { event.accepted = false; hide() }
    Connections {
        target: win.owner
        function onClosing(event) { win.hide() }
    }

    FocusScope {
        anchors.fill: parent
        focus: true
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Escape && win.visible) {
                win.hide()
                event.accepted = true
            }
        }

        // Lazy-load the studio UI only while visible (0 idle CPU/RAM when closed).
        Loader {
            id: studioLoader
            anchors.fill: parent
            active: win.visible
            sourceComponent: Rectangle {
                id: frame
                color: Theme.bg
                radius: Theme.rWindow
                border.width: 1
                border.color: Theme.stroke2
                clip: true

                readonly property var nrLayer: win.activeLayer
                readonly property bool hasLayer: nrLayer !== null
                readonly property bool residualStack: hasLayer && (nrLayer.residualStack ?? false)
                readonly property bool amdNr: hasLayer && (nrLayer.runtime === 4)
                readonly property int labModel: hasLayer ? (nrLayer.labModel ?? 0) : 0
                readonly property bool runtimeAvailable: hasLayer && Support.available(veyra, "nr" + nrLayer.runtime)

                readonly property var residualSpecs: residualStack ? [
                    {key:"stackStrength",label:qsTr("叠加强度"),hint:qsTr("0 旁路这一层，1 完整叠加"),min:0,max:1,defaultValue:1},
                    {key:"darken",label:qsTr("暗部对比力度"),hint:qsTr("控制 AI 加深暗部的程度"),min:0,max:3.5,defaultValue:1},
                    {key:"brighten",label:qsTr("亮部提亮力度"),hint:qsTr("控制 AI 提亮高光与细节的程度"),min:0,max:3.5,defaultValue:1},
                    {key:"color",label:qsTr("色彩增艳力度"),hint:qsTr("控制 AI 增强色彩饱和的程度"),min:0,max:3.5,defaultValue:1},
                    {key:"stackLimit",label:qsTr("变化限制"),hint:qsTr("压低过强的明暗与色彩变化"),min:0,max:1,defaultValue:0},
                    {key:"stackDetail",label:qsTr("细节叠加"),hint:qsTr("优先叠加边缘与纹理"),min:0,max:1,defaultValue:0}
                ] : [
                    {key:"total",label:qsTr("总增强力度"),hint:qsTr("整体倍率（最高 5.00）；默认 1.00"),min:0,max:5,defaultValue:1},
                    {key:"darken",label:qsTr("暗部对比力度"),hint:qsTr("控制 AI 让暗处更深邃的程度"),min:0,max:3.5,defaultValue:1},
                    {key:"brighten",label:qsTr("亮部提亮力度"),hint:qsTr("控制 AI 提亮高光与细节的程度"),min:0,max:3.5,defaultValue:1},
                    {key:"color",label:qsTr("色彩增艳力度"),hint:qsTr("控制 AI 增加色彩饱和的程度"),min:0,max:3.5,defaultValue:1},
                    {key:"luminance",label:qsTr("明暗层次力度"),hint:qsTr("控制 AI 增强明暗立体感的程度"),min:0,max:3.5,defaultValue:1}
                ]

                readonly property var correctionSpecs: [
                    {key:"hueProtection",label:qsTr("防偏色（色相保护）"),hint:qsTr("防止肤色或物体偏黄偏红，保留原色相"),min:0,max:1,defaultValue:1},
                    {key:"chromaProtection",label:qsTr("防过艳（色度保护）"),hint:qsTr("限制过度增艳，保留自然润色"),min:0,max:1,defaultValue:0.75},
                    {key:"neutralProtection",label:qsTr("白墙防染色"),hint:qsTr("防止白墙、白云和灰色区域染上杂色"),min:0,max:1,defaultValue:0},
                    {key:"colorRetention",label:qsTr("原图色彩保留"),hint:qsTr("1.00 为完全保留原图色相与饱和度"),min:0,max:1,defaultValue:0},
                    {key:"luminanceRetention",label:qsTr("原图亮度保留"),hint:qsTr("1.00 为完全保留原图亮度"),min:0,max:1,defaultValue:0},
                    {key:"shadowProtection",label:qsTr("暗部防死黑"),hint:qsTr("减少暗处压死，保留阴影细节"),min:0,max:1,defaultValue:0},
                    {key:"highlightProtection",label:qsTr("防过曝（高光保护）"),hint:qsTr("防止天空灯光发白刺眼"),min:0,max:1,defaultValue:1},
                    {key:"localCompression",label:qsTr("局部柔化保护"),hint:qsTr("缓和局部过强的明暗与颜色跳变"),min:0,max:1,defaultValue:0.75},
                    {key:"temporalStability",label:qsTr("时域抗闪稳定"),hint:qsTr("减轻播放时的细微闪烁"),min:0,max:1,defaultValue:0.8}
                ]

                function editLayer(key, value) {
                    if (!hasLayer) return
                    veyra.setNrLayerParameter(nrLayer.index, key, value)
                }

                // Neural Weight Studio state
                property var labAxes: []
                property string labStatus: ""
                property string labViewMode: "core"   // core | eq | list
                property int labGroupFilter: -1       // -1 all general | 0..3
                property int eqGroupFilter: 4         // 4 BlockStrength | 5 BlockPosition | 6 BlockTemperature
                property bool labEditedOnly: false
                property string labQuery: ""

                function refreshLab() {
                    if (!hasLayer || labModel <= 0) {
                        labAxes = []
                        labStatus = ""
                        return
                    }
                    labAxes = veyra.nrModelLabAxes(nrLayer.index, labModel)
                    labStatus = veyra.nrModelLabStatus(labModel)
                }
                Component.onCompleted: refreshLab()
                onNrLayerChanged: refreshLab()
                onLabModelChanged: refreshLab()
                Connections {
                    target: veyra
                    function onNrLayersChanged() { frame.refreshLab() }
                    function onSnapshotChanged() { if (frame.labModel > 0) frame.labStatus = veyra.nrModelLabStatus(frame.labModel) }
                    function onNrLabPreviewChanged() { if (frame.labModel > 0) frame.labStatus = veyra.nrModelLabStatus(frame.labModel) }
                }

                readonly property int editedLabCount: {
                    let c = 0
                    for (let i = 0; i < labAxes.length; ++i) if (labAxes[i].edited) ++c
                    return c
                }

                component StudioSliderRow: VRow {
                    id: sRow
                    required property var spec
                    required property double amount
                    signal edited(double val)
                    property bool live: true
                    property int decimals: 2
                    label: spec.label
                    hint: spec.hint ?? ""
                    value: amount.toFixed(decimals)
                    VSlider {
                        valueFromModel: true
                        live: sRow.live
                        inputDecimals: sRow.decimals
                        resettable: true
                        defaultValue: sRow.spec.defaultValue ?? 1
                        implicitWidth: 140
                        from: sRow.spec.min
                        to: sRow.spec.max
                        value: sRow.amount
                        onMoved: v => { if (sRow.visible && sRow.enabled) sRow.edited(v) }
                    }
                }

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    // ---- Draggable Header Bar ----
                    Rectangle {
                        Layout.fillWidth: true
                        height: 50
                        color: Theme.card
                        Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Theme.stroke }
                        MouseArea {
                            anchors.fill: parent
                            onPressed: win.startSystemMove()
                            onDoubleClicked: win.visibility === Window.Maximized ? win.showNormal() : win.showMaximized()
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 12
                            spacing: 10

                            VIcon { name: "sparkles"; size: 16; color: Theme.accent }
                            Text {
                                text: qsTr("NR 画质精调工作台")
                                color: Theme.t1
                                font.family: Theme.fontUi
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }

                            // Layer Switcher Pills
                            Row {
                                spacing: 4
                                Repeater {
                                    model: win.allLayers
                                    delegate: VButton {
                                        required property var modelData
                                        required property int index
                                        readonly property bool active: frame.hasLayer && modelData.index === frame.nrLayer.index
                                        text: (modelData.residualStack ? qsTr("残差层 ") : qsTr("NR 层 ")) + (index + 1)
                                        primary: active
                                        ghost: !active
                                        fontSize: Theme.fsSmall
                                        onClicked: win.targetNodeIndex = modelData.index
                                    }
                                }
                            }

                            Item { Layout.fillWidth: true }

                            // Hold-to-Compare Original button
                            Rectangle {
                                id: holdOrigBtn
                                implicitWidth: holdOrigRow.implicitWidth + 18
                                implicitHeight: 28
                                radius: Theme.rCtl
                                color: holdOrigArea.pressed ? Theme.accent : Theme.card2
                                border.width: 1
                                border.color: holdOrigArea.pressed ? Theme.accent : Theme.stroke2
                                Row {
                                    id: holdOrigRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    VIcon { name: "eye"; size: 12; color: holdOrigArea.pressed ? Theme.accentInk : Theme.t2; anchors.verticalCenter: parent.verticalCenter }
                                    Text {
                                        text: qsTr("按住对比原画")
                                        color: holdOrigArea.pressed ? Theme.accentInk : Theme.t1
                                        font.family: Theme.fontUi
                                        font.pixelSize: Theme.fsSmall
                                    }
                                }
                                MouseArea {
                                    id: holdOrigArea
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onPressed: veyra.holdOriginal(true)
                                    onReleased: veyra.holdOriginal(false)
                                    onCanceled: veyra.holdOriginal(false)
                                }
                            }

                            VButton {
                                text: qsTr("恢复默认")
                                ghost: true
                                fontSize: Theme.fsSmall
                                enabled: frame.hasLayer
                                onClicked: if (frame.hasLayer) veyra.resetNrLayer(frame.nrLayer.index)
                            }
                            VButton {
                                icon: true
                                iconName: "pin"
                                ghost: !win.pinned
                                primary: win.pinned
                                tip: win.pinned ? qsTr("取消置顶") : qsTr("窗口置顶")
                                onClicked: win.pinnedToggled(!win.pinned)
                            }
                            VButton {
                                icon: true
                                iconName: "x"
                                ghost: true
                                tip: qsTr("关闭工作台")
                                onClicked: win.hide()
                            }
                        }
                    }

                    // ---- Workspace Tab Bar ----
                    Rectangle {
                        Layout.fillWidth: true
                        height: 44
                        color: Theme.bg
                        Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Theme.stroke }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 10
                            VSeg {
                                objectName: "nr-studio-tabs"
                                options: {
                                    const list = [
                                        { id: "core", label: qsTr("核心塑形") },
                                        { id: "detail", label: qsTr("光影与细节") }
                                    ]
                                    if (frame.labModel > 0 && !frame.residualStack)
                                        list.push({ id: "neural", label: qsTr("神经权重工坊 · %1").arg(frame.labModel === 1 ? "A" : "B") + (frame.editedLabCount > 0 ? " (" + frame.editedLabCount + ")" : "") })
                                    return list
                                }
                                current: win.activeTab === "neural" && (frame.labModel <= 0 || frame.residualStack) ? "core" : win.activeTab
                                onPicked: id => win.activeTab = id
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                visible: frame.hasLayer
                                text: frame.residualStack
                                      ? qsTr("低成本残差层 · 复用上游 NR 变化")
                                      : (frame.amdNr ? qsTr("AMD NR 管线")
                                                     : qsTr("模型 %1 · %2").arg(frame.labModel === 1 ? "A（高精度）" : frame.labModel === 2 ? "B（性能优先）" : "NR")
                                                                           .arg(frame.nrLayer.sizePercent ? (frame.nrLayer.sizePercent + "%") : qsTr("预设分辨率")))
                                color: Theme.t3
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsSmall
                            }
                        }
                    }

                    // ---- Empty State ----
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !frame.hasLayer
                        Text {
                            anchors.centerIn: parent
                            text: qsTr("当前效果链中没有 NR 画质增强层，请先在主界面添加一层 NR。")
                            color: Theme.t2
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsBody
                        }
                    }

                    // ---- Tab 1: 核心塑形 (Core Sculpting + 2D Pad + Working Skin Control) ----
                    Flickable {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: frame.hasLayer && win.activeTab === "core"
                        contentWidth: width
                        contentHeight: coreBody.implicitHeight + 28
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        GridLayout {
                            id: coreBody
                            width: parent.width - 28
                            x: 14; y: 14
                            columns: win.width >= 760 ? 2 : 1
                            columnSpacing: 14
                            rowSpacing: 12

                            // Left column: Core Strength, Style, Skin (with autoMask linkage!)
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                spacing: 10

                                VGroup {
                                    Layout.fillWidth: true
                                    StudioSliderRow {
                                        visible: !frame.residualStack
                                        spec: ({ key: "total", label: qsTr("总增强力度"), hint: qsTr("整体倍率（最高 5.00，实时生效不卡顿）"), min: 0, max: 5, defaultValue: 1 })
                                        amount: frame.hasLayer ? (frame.nrLayer.total ?? 1) : 1
                                        onEdited: v => frame.editLayer("total", v)
                                    }
                                    StudioSliderRow {
                                        visible: frame.residualStack
                                        spec: ({ key: "stackStrength", label: qsTr("叠加强度"), hint: qsTr("0 旁路此层，1 完整叠加"), min: 0, max: 1, defaultValue: 1 })
                                        amount: frame.hasLayer ? (frame.nrLayer.stackStrength ?? 1) : 1
                                        onEdited: v => frame.editLayer("stackStrength", v)
                                    }
                                    StudioSliderRow {
                                        visible: !frame.residualStack
                                        spec: ({ key: "intensity", label: qsTr("AI 模型强度"), hint: qsTr("神经网络内部干预深度（0.00 ~ 1.00）"), min: 0, max: 1, defaultValue: 1 })
                                        amount: frame.hasLayer ? (frame.nrLayer.intensity ?? 1) : 1
                                        onEdited: v => frame.editLayer("intensity", v)
                                    }
                                    VRow {
                                        visible: !frame.residualStack && !frame.amdNr
                                        label: qsTr("画面基调预设")
                                        hint: qsTr("切换模型原生风格倾向（0 自然写实 · 1 影院立体 · 2 通透鲜活）")
                                        VSeg {
                                            options: [
                                                { id: "0", label: qsTr("自然写实") },
                                                { id: "1", label: qsTr("影院立体") },
                                                { id: "2", label: qsTr("通透鲜活") }
                                            ]
                                            current: frame.hasLayer ? String(frame.nrLayer.style ?? 0) : "0"
                                            onPicked: id => frame.editLayer("style", Number(id))
                                        }
                                    }
                                }

                                // Portrait & Skin Protection Card (Fixed with UseAutoMask linkage!)
                                VGroup {
                                    Layout.fillWidth: true
                                    visible: !frame.residualStack && !frame.amdNr
                                    VRow {
                                        label: qsTr("人像肤质精修")
                                        hint: (frame.hasLayer && frame.nrLayer.skin >= 0)
                                              ? qsTr("已自动联动智能遮罩（UseAutoMask=1），实时作用于人物皮肤结构")
                                              : qsTr("关闭时交由模型自动处理；开启后可精细控制人物皮肤质感")
                                        VSwitch {
                                            checked: frame.hasLayer && frame.nrLayer.skin >= 0
                                            onToggled: on => frame.editLayer("skin", on ? 1.0 : -1.0)
                                        }
                                    }
                                    StudioSliderRow {
                                        visible: frame.hasLayer && frame.nrLayer.skin >= 0
                                        spec: ({ key: "skin", label: qsTr("肤质质感强度"), hint: qsTr("低值更柔和细腻，1.00 标准，高值保留更多皮肤微纹理"), min: 0, max: 2, defaultValue: 1 })
                                        amount: frame.hasLayer ? Math.max(0, frame.nrLayer.skin) : 1
                                        onEdited: v => frame.editLayer("skin", v)
                                    }
                                    VRow {
                                        label: qsTr("手动强制智能遮罩")
                                        hint: qsTr("开启人像肤质精修时已自动生效；也可单独开启供背景/前景识别")
                                        VSwitch {
                                            checked: frame.hasLayer && (frame.nrLayer.autoMask || frame.nrLayer.skin >= 0)
                                            enabled: !(frame.hasLayer && frame.nrLayer.skin >= 0)
                                            opacity: enabled ? 1 : 0.65
                                            onToggled: on => frame.editLayer("autoMask", on ? 1 : 0)
                                        }
                                    }
                                    VRow {
                                        label: qsTr("界面文字防涂抹")
                                        hint: qsTr("保护游戏 HUD 与细小字幕边缘清晰度")
                                        VSwitch {
                                            checked: frame.hasLayer && (frame.nrLayer.uiCorrection ?? false)
                                            onToggled: on => frame.editLayer("uiCorrection", on ? 1 : 0)
                                        }
                                    }
                                }
                            }

                            // Right column: Interactive 2D Sculpt Pad (Structure X x Tone Y)
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                spacing: 10
                                visible: !frame.residualStack && !frame.amdNr

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: 278
                                    radius: Theme.rCard
                                    color: Theme.card
                                    border.width: 1
                                    border.color: Theme.stroke

                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.margins: 12
                                        spacing: 8
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Text {
                                                text: qsTr("2D 质感触控板")
                                                color: Theme.t1
                                                font.family: Theme.fontUi
                                                font.pixelSize: Theme.fsBody
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                text: qsTr("横轴：局部结构 · 纵轴：局部明暗")
                                                color: Theme.t3
                                                font.family: Theme.fontUi
                                                font.pixelSize: Theme.fsSmall
                                            }
                                            Item { Layout.fillWidth: true }
                                            VButton {
                                                text: qsTr("归位")
                                                ghost: true
                                                fontSize: Theme.fsSmall
                                                onClicked: { frame.editLayer("structure", 1.0); frame.editLayer("tone", 1.0) }
                                            }
                                        }

                                        Item {
                                            id: padBox
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true
                                            readonly property double curX: frame.hasLayer ? Math.max(0, Math.min(1, frame.nrLayer.structure ?? 1)) : 1
                                            readonly property double curY: frame.hasLayer ? Math.max(0, Math.min(1, frame.nrLayer.tone ?? 1)) : 1

                                            Rectangle {
                                                anchors.fill: parent
                                                radius: Theme.rCtl
                                                color: Theme.card2
                                                border.width: 1
                                                border.color: Theme.stroke
                                                // Grid lines
                                                Repeater {
                                                    model: [0.25, 0.5, 0.75]
                                                    delegate: Rectangle {
                                                        required property double modelData
                                                        x: parent.width * modelData
                                                        y: 0; width: 1; height: parent.height
                                                        color: Theme.tint(0.07)
                                                    }
                                                }
                                                Repeater {
                                                    model: [0.25, 0.5, 0.75]
                                                    delegate: Rectangle {
                                                        required property double modelData
                                                        x: 0; y: parent.height * modelData
                                                        width: parent.width; height: 1
                                                        color: Theme.tint(0.07)
                                                    }
                                                }
                                                // Corner hints
                                                Text { anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 6; text: qsTr("柔和 / 轻影调"); color: Theme.t3; font.pixelSize: 10 }
                                                Text { anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 6; text: qsTr("锐利结构 / 强明暗"); color: Theme.t3; font.pixelSize: 10 }
                                                // Crosshair & handle
                                                Rectangle {
                                                    x: Math.round(padBox.curX * (parent.width - 16) + 8)
                                                    y: 0; width: 1; height: parent.height
                                                    color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35)
                                                }
                                                Rectangle {
                                                    x: 0
                                                    y: Math.round((1 - padBox.curY) * (parent.height - 16) + 8)
                                                    width: parent.width; height: 1
                                                    color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35)
                                                }
                                                Rectangle {
                                                    width: 16; height: 16; radius: 8
                                                    x: padBox.curX * (parent.width - 16)
                                                    y: (1 - padBox.curY) * (parent.height - 16)
                                                    color: Theme.accent
                                                    border.width: 2
                                                    border.color: "#FFFFFF"
                                                }
                                                MouseArea {
                                                    anchors.fill: parent
                                                    cursorShape: Qt.CrossCursor
                                                    function applyPos(mx, my) {
                                                        const sx = Math.max(0, Math.min(1, Math.round((mx / Math.max(1, width)) * 100) / 100))
                                                        const ty = Math.max(0, Math.min(1, Math.round((1 - my / Math.max(1, height)) * 100) / 100))
                                                        frame.editLayer("structure", sx)
                                                        frame.editLayer("tone", ty)
                                                    }
                                                    onPressed: m => applyPos(m.x, m.y)
                                                    onPositionChanged: m => { if (pressed) applyPos(m.x, m.y) }
                                                    onDoubleClicked: { frame.editLayer("structure", 1.0); frame.editLayer("tone", 1.0) }
                                                }
                                            }
                                        }
                                    }
                                }

                                VGroup {
                                    Layout.fillWidth: true
                                    StudioSliderRow {
                                        spec: ({ key: "tone", label: qsTr("局部明暗"), min: 0, max: 1, defaultValue: 1 })
                                        amount: frame.hasLayer ? (frame.nrLayer.tone ?? 1) : 1
                                        onEdited: v => frame.editLayer("tone", v)
                                    }
                                    StudioSliderRow {
                                        spec: ({ key: "structure", label: qsTr("局部结构"), min: 0, max: 1, defaultValue: 1 })
                                        amount: frame.hasLayer ? (frame.nrLayer.structure ?? 1) : 1
                                        onEdited: v => frame.editLayer("structure", v)
                                    }
                                }
                            }
                        }
                    }

                    // ---- Tab 2: 光影与细节 (Residual + FineTune + Anti-Distortion Protection) ----
                    Flickable {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: frame.hasLayer && win.activeTab === "detail"
                        contentWidth: width
                        contentHeight: detailBody.implicitHeight + 28
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        GridLayout {
                            id: detailBody
                            width: parent.width - 28
                            x: 14; y: 14
                            columns: win.width >= 760 ? 2 : 1
                            columnSpacing: 14
                            rowSpacing: 12

                            // Left Column: Residual Power + Multi-band Fine Tune
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                spacing: 10

                                VGroup {
                                    Layout.fillWidth: true
                                    Repeater {
                                        model: frame.residualSpecs
                                        delegate: StudioSliderRow {
                                            required property var modelData
                                            spec: modelData
                                            amount: frame.hasLayer ? (frame.nrLayer[modelData.key] ?? modelData.defaultValue) : modelData.defaultValue
                                            onEdited: v => frame.editLayer(modelData.key, v)
                                        }
                                    }
                                }

                                VGroup {
                                    Layout.fillWidth: true
                                    VRow {
                                        label: qsTr("分区光影与分频微调")
                                        hint: qsTr("按暗/中/高三区与大面/局部/精细三频段精细塑形（4K 自动等比放大半径）")
                                        VSwitch {
                                            checked: frame.hasLayer && (frame.nrLayer.fineTune?.enabled ?? false)
                                            onToggled: on => frame.editLayer("fine.enabled", on ? 1 : 0)
                                        }
                                    }
                                    Repeater {
                                        model: (frame.hasLayer && (frame.nrLayer.fineTune?.enabled ?? false)) ? [
                                            {key:"shadows",label:qsTr("暗部区域响应"),min:0,max:4,defaultValue:1},
                                            {key:"midtones",label:qsTr("中间调立体感"),min:0,max:4,defaultValue:1},
                                            {key:"highlights",label:qsTr("高光区域响应"),min:0,max:4,defaultValue:1},
                                            {key:"tone",label:qsTr("大面体块光影"),min:0,max:4,defaultValue:1},
                                            {key:"clarity",label:qsTr("局部微反差"),min:0,max:4,defaultValue:1},
                                            {key:"texture",label:qsTr("精细材质纹理"),min:0,max:4,defaultValue:1},
                                            {key:"radius",label:qsTr("空间分离半径"),min:1,max:4,defaultValue:2},
                                            {key:"hue",label:qsTr("色相鲜活度"),min:0,max:4,defaultValue:1},
                                            {key:"darkHalo",label:qsTr("暗边光晕收敛"),min:0,max:1,defaultValue:0},
                                            {key:"brightHalo",label:qsTr("亮边光晕收敛"),min:0,max:1,defaultValue:0},
                                            {key:"maxBrighten",label:qsTr("提亮安全上限（档）"),hint:qsTr("0 不限制"),min:0,max:4,defaultValue:0},
                                            {key:"maxDarken",label:qsTr("压暗安全上限（档）"),hint:qsTr("0 不限制"),min:0,max:4,defaultValue:0},
                                            {key:"maxChroma",label:qsTr("色度安全上限"),hint:qsTr("0 不限制"),min:0,max:2,defaultValue:0}
                                        ] : []
                                        delegate: StudioSliderRow {
                                            required property var modelData
                                            spec: modelData
                                            amount: frame.nrLayer.fineTune?.[modelData.key] ?? modelData.defaultValue
                                            onEdited: v => frame.editLayer("fine." + modelData.key, v)
                                        }
                                    }
                                    VButton {
                                        visible: frame.hasLayer && (frame.nrLayer.fineTune?.enabled ?? false)
                                        text: qsTr("重置分频微调")
                                        ghost: true
                                        onClicked: frame.editLayer("fine.reset", 1)
                                    }
                                }
                            }

                            // Right Column: Anti-Distortion Guardrails
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                spacing: 10
                                visible: !frame.residualStack

                                VGroup {
                                    Layout.fillWidth: true
                                    VRow {
                                        label: qsTr("画质防失真护栏")
                                        hint: qsTr("在塑形后自动约束偏色、过曝、死黑与闪烁")
                                        VSwitch {
                                            checked: frame.hasLayer && (frame.nrLayer.correctionEnabled ?? false)
                                            onToggled: on => frame.editLayer("correctionEnabled", on ? 1 : 0)
                                        }
                                    }
                                    VRow {
                                        visible: frame.hasLayer && (frame.nrLayer.correctionEnabled ?? false)
                                        label: qsTr("护栏模式")
                                        VSeg {
                                            options: [{ id: "1", label: qsTr("智能自动") }, { id: "0", label: qsTr("手动精调") }]
                                            current: (frame.hasLayer && (frame.nrLayer.correctionAuto ?? true)) ? "1" : "0"
                                            onPicked: id => frame.editLayer("correctionAuto", Number(id))
                                        }
                                    }
                                    StudioSliderRow {
                                        visible: frame.hasLayer && (frame.nrLayer.correctionEnabled ?? false) && (frame.nrLayer.correctionAuto ?? true)
                                        spec: ({ key: "correctionAmount", label: qsTr("智能护栏力度"), min: 0, max: 1, defaultValue: 1 })
                                        amount: frame.hasLayer ? (frame.nrLayer.correctionAmount ?? 1) : 1
                                        onEdited: v => frame.editLayer("correctionAmount", v)
                                    }
                                    Repeater {
                                        model: (frame.hasLayer && (frame.nrLayer.correctionEnabled ?? false) && !(frame.nrLayer.correctionAuto ?? true))
                                               ? frame.correctionSpecs : []
                                        delegate: StudioSliderRow {
                                            required property var modelData
                                            spec: modelData
                                            amount: frame.nrLayer[modelData.key] ?? modelData.defaultValue
                                            onEdited: v => frame.editLayer(modelData.key, v)
                                        }
                                    }
                                    VButton {
                                        visible: frame.hasLayer && (frame.nrLayer.correctionEnabled ?? false) && !(frame.nrLayer.correctionAuto ?? true)
                                        text: qsTr("载入当前风格的推荐护栏值")
                                        ghost: true
                                        onClicked: frame.editLayer("correctionUseAuto", 1)
                                    }
                                }
                            }
                        }
                    }

                    // ---- Tab 3: 神经权重工坊 (Original Neural Weight Studio + Block EQ Matrix) ----
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.margins: 14
                        spacing: 10
                        visible: frame.hasLayer && !frame.residualStack && frame.labModel > 0 && win.activeTab === "neural"

                        // Top Control Strip
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: labStripCol.implicitHeight + 16
                            radius: Theme.rCard
                            color: Theme.card
                            border.width: 1
                            border.color: Theme.stroke
                            ColumnLayout {
                                id: labStripCol
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10
                                    VSwitch {
                                        checked: frame.hasLayer && (frame.nrLayer.labEnabled ?? false)
                                        onToggled: on => veyra.setNrModelLabEnabled(frame.nrLayer.index, frame.labModel, on)
                                    }
                                    ColumnLayout {
                                        spacing: 1
                                        Text {
                                            text: qsTr("启用神经权重定制（同型号 NR 层共享）")
                                            color: Theme.t1
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.fsBody
                                            font.weight: Font.Medium
                                        }
                                        Text {
                                            text: frame.labStatus.length > 0 ? frame.labStatus : qsTr("松开控件后自动重建权重并生效")
                                            color: Theme.t3
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.fsSmall
                                        }
                                    }
                                    Item { Layout.fillWidth: true }
                                    VButton {
                                        text: qsTr("撤销")
                                        ghost: true; fontSize: Theme.fsSmall
                                        enabled: frame.hasLayer && (frame.nrLayer.labCanUndo ?? false)
                                        onClicked: veyra.undoNrModelLab(frame.nrLayer.index, frame.labModel)
                                    }
                                    VButton {
                                        text: qsTr("复制配方")
                                        ghost: true; fontSize: Theme.fsSmall
                                        onClicked: veyra.copyNrModelLabRecipe(frame.nrLayer.index, frame.labModel)
                                    }
                                    VButton {
                                        text: qsTr("粘贴配方")
                                        ghost: true; fontSize: Theme.fsSmall
                                        onClicked: veyra.pasteNrModelLabRecipe(frame.nrLayer.index, frame.labModel, 0)
                                    }
                                    VButton {
                                        text: qsTr("还原全部")
                                        ghost: true; fontSize: Theme.fsSmall
                                        onClicked: veyra.resetNrModelLab(frame.nrLayer.index, frame.labModel, -1)
                                    }
                                }

                                // View mode & filter toolbar
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    VSeg {
                                        options: [
                                            { id: "core", label: qsTr("核心主控权重") },
                                            { id: "eq", label: qsTr("神经块 EQ 矩阵") },
                                            { id: "list", label: qsTr("全部参数列表") }
                                        ]
                                        current: frame.labViewMode
                                        onPicked: id => frame.labViewMode = id
                                    }
                                    DialogTextField {
                                        visible: frame.labViewMode !== "eq"
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 160
                                        placeholder: qsTr("搜索中文名称、英文键名或编号…")
                                        text: frame.labQuery
                                        onTextChanged: frame.labQuery = text
                                    }
                                    VButton {
                                        visible: frame.labViewMode !== "eq"
                                        text: qsTr("仅看已改 (%1)").arg(frame.editedLabCount)
                                        primary: frame.labEditedOnly
                                        ghost: !frame.labEditedOnly
                                        fontSize: Theme.fsSmall
                                        onClicked: frame.labEditedOnly = !frame.labEditedOnly
                                    }
                                    VSeg {
                                        visible: frame.labViewMode === "eq"
                                        options: [
                                            { id: "4", label: qsTr("响应强度") },
                                            { id: "5", label: qsTr("空间位置权重") },
                                            { id: "6", label: qsTr("活跃温度") }
                                        ]
                                        current: String(frame.eqGroupFilter)
                                        onPicked: id => frame.eqGroupFilter = Number(id)
                                    }
                                }
                            }
                        }

                        // Category Filter Pills for Core Mode
                        RowLayout {
                            Layout.fillWidth: true
                            visible: frame.labViewMode === "core"
                            spacing: 6
                            Repeater {
                                model: [
                                    { id: -1, label: qsTr("全部核心 (35)") },
                                    { id: 1, label: qsTr("光影与色度") },
                                    { id: 0, label: qsTr("输入与肤质遮罩") },
                                    { id: 2, label: qsTr("注意力聚焦") },
                                    { id: 3, label: qsTr("解码还原") }
                                ]
                                delegate: VButton {
                                    required property var modelData
                                    text: modelData.label
                                    primary: frame.labGroupFilter === modelData.id
                                    ghost: frame.labGroupFilter !== modelData.id
                                    fontSize: Theme.fsSmall
                                    onClicked: frame.labGroupFilter = modelData.id
                                }
                            }
                            Item { Layout.fillWidth: true }
                            // Paused-frame A/B quick switcher
                            Row {
                                visible: veyra.hasSource && !veyra.isCapture && (veyra.paused || veyra.isImage)
                                spacing: 4
                                VButton { text: qsTr("原画"); fontSize: Theme.fsSmall; ghost: veyra.nrLabPreviewMode !== 3; onClicked: veyra.setNrLabPreviewMode(3, frame.nrLayer.index, frame.labModel) }
                                VButton { text: qsTr("当前配方"); fontSize: Theme.fsSmall; ghost: veyra.nrLabPreviewMode !== 0; onClicked: veyra.setNrLabPreviewMode(0, frame.nrLayer.index, frame.labModel) }
                                VButton { text: qsTr("上次配方"); fontSize: Theme.fsSmall; ghost: veyra.nrLabPreviewMode !== 2; enabled: frame.nrLayer.labCanUndo ?? false; onClicked: veyra.setNrLabPreviewMode(2, frame.nrLayer.index, frame.labModel) }
                            }
                        }

                        // Sub-View A: Interactive Neural Block EQ Matrix
                        NrBlockEqMatrix {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: frame.labViewMode === "eq"
                            nodeIndex: frame.hasLayer ? frame.nrLayer.index : -1
                            modelId: frame.labModel
                            labActive: frame.hasLayer && (frame.nrLayer.labEnabled ?? false)
                            metricTitle: frame.eqGroupFilter === 4 ? qsTr("块响应强度")
                                       : frame.eqGroupFilter === 5 ? qsTr("块空间位置权重") : qsTr("块活跃温度")
                            blockAxes: frame.labAxes.filter(a => a.group === frame.eqGroupFilter)
                            onCommitBatch: edits => veyra.setNrModelLabAxesBatch(frame.nrLayer.index, frame.labModel, edits)
                            onResetGroup: veyra.resetNrModelLab(frame.nrLayer.index, frame.labModel, frame.eqGroupFilter)
                        }

                        // Sub-View B & C: 2-Column Compact Grid (Core) / Full Searchable List
                        GridView {
                            id: axisGrid
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: frame.labViewMode !== "eq"
                            clip: true
                            readonly property int cols: width >= 720 ? 2 : 1
                            cellWidth: Math.floor(width / cols)
                            cellHeight: 54
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                            model: {
                                const q = frame.labQuery.trim().toLowerCase()
                                return frame.labAxes.filter(a => {
                                    if (frame.labEditedOnly && !a.edited) return false
                                    if (frame.labViewMode === "core" && q.length === 0) {
                                        if (a.group >= 4) return false
                                        if (frame.labGroupFilter >= 0 && a.group !== frame.labGroupFilter) return false
                                    }
                                    if (q.length > 0) {
                                        return String(a.id).includes(q)
                                            || (a.label || "").toLowerCase().includes(q)
                                            || (a.rawLabel || "").toLowerCase().includes(q)
                                            || (a.key || "").toLowerCase().includes(q)
                                    }
                                    return true
                                })
                            }
                            delegate: Item {
                                required property var modelData
                                width: axisGrid.cellWidth
                                height: axisGrid.cellHeight
                                Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: 3
                                    radius: Theme.rCtl
                                    color: Theme.card2
                                    border.width: 1
                                    border.color: modelData.edited
                                        ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.55)
                                        : Theme.stroke
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        spacing: 8
                                        Rectangle {
                                            width: 6; height: 6; radius: 3
                                            color: modelData.edited ? Theme.accent : "transparent"
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 1
                                            Text {
                                                Layout.fillWidth: true
                                                elide: Text.ElideRight
                                                text: modelData.label
                                                color: Theme.t1
                                                font.family: Theme.fontUi
                                                font.pixelSize: Theme.fsSmall
                                                font.weight: modelData.edited ? Font.Medium : Font.Normal
                                            }
                                            Text {
                                                text: "#" + modelData.id + " · " + modelData.key
                                                color: Theme.t3
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                        }
                                        VSlider {
                                            implicitWidth: 118
                                            valueFromModel: true
                                            live: false
                                            resettable: true
                                            defaultValue: modelData.neutral
                                            from: modelData.minimum
                                            to: modelData.maximum
                                            value: modelData.value
                                            onMoved: v => veyra.setNrModelLabAxis(frame.nrLayer.index, frame.labModel, modelData.id, v)
                                        }
                                        Text {
                                            text: Number(modelData.value).toFixed(2)
                                            color: modelData.edited ? Theme.accent : Theme.t2
                                            font.family: Theme.fontMono
                                            font.pixelSize: Theme.fsSmall
                                            Layout.preferredWidth: 38
                                            horizontalAlignment: Text.AlignRight
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // 8-edge native frameless resize handles (matching PlaylistWindow).
        Repeater {
            model: [
                { e: Qt.LeftEdge, c: Qt.SizeHorCursor }, { e: Qt.RightEdge, c: Qt.SizeHorCursor },
                { e: Qt.TopEdge, c: Qt.SizeVerCursor }, { e: Qt.BottomEdge, c: Qt.SizeVerCursor },
                { e: Qt.LeftEdge | Qt.TopEdge, c: Qt.SizeFDiagCursor }, { e: Qt.RightEdge | Qt.BottomEdge, c: Qt.SizeFDiagCursor },
                { e: Qt.RightEdge | Qt.TopEdge, c: Qt.SizeBDiagCursor }, { e: Qt.LeftEdge | Qt.BottomEdge, c: Qt.SizeBDiagCursor }
            ]
            delegate: MouseArea {
                required property var modelData
                readonly property bool l: (modelData.e & Qt.LeftEdge) !== 0
                readonly property bool r: (modelData.e & Qt.RightEdge) !== 0
                readonly property bool t: (modelData.e & Qt.TopEdge) !== 0
                readonly property bool b: (modelData.e & Qt.BottomEdge) !== 0
                readonly property bool corner: (l || r) && (t || b)
                z: 130
                width: corner ? 12 : (l || r) ? 6 : win.width - 24
                height: corner ? 12 : (t || b) ? 6 : win.height - 24
                x: l ? 0 : r ? win.width - width : 12
                y: t ? 0 : b ? win.height - height : 12
                cursorShape: modelData.c
                onPressed: win.startSystemResize(modelData.e)
            }
        }
    }
}
