// 专业模式 · 列表视图, rebuilt from the design (pages-pro.js + pages.css .pro).
//
// The design's grid: 1fr | 376px columns, rows auto | 1fr | auto, gap 10,
// padding 14. The inspector spans rows 2-3 on the right; the three meters sit
// under the video with room for the active rate-policy explanation.
//
// The chain order is fixed (SR → NR layers → protect → HDR → 补帧) and is NOT
// reorderable here: the user's reason was that dragging breaks the pipeline for
// beginners. Node mode is where free arrangement lives, and it is a separate page
// reached through the view toggle (which confirms first, per the design).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "EffectSupport.js" as Support
import QtQuick.Shapes
import QtQuick.Effects

VPage {
    id: root
    property real topChromeInset: 0
    readonly property bool nrWarmingUp: nrWarmup.active
    dragStripHeight: (head.compact ? 92 : 56) + root.topChromeInset
    property alias videoBackgroundHost: videoArea
    signal requestPage(string page)
    signal requestDialog(string key)
    signal requestFullscreen()
    signal requestGuide()
    signal requestDiagnostics()
    signal requestSettingsSection(string sec)
    signal requestNrTuning(int nodeIndex, string initialTab)
    property bool controllerPanelAvailable: false
    property bool controllerPanelOpen: false
    signal requestControllerPanel()
    // Fullscreen quick-adjust (Home, Main.qml): only the inspector is shown, moved
    // to the left of the picture, cut out of the native video window.
    property bool overlay: false
    property bool onboardingActive: false
    property bool playlistActionEnabled: true
    function saveOnboardingView() {
        return { tab: tab, scroll: inspFlick.contentY, fgOpen: fgCard.open,
                 flowOpen: fgFlowGroup.expanded }
    }
    function restoreOnboardingView(view) {
        fgCard.open = view.fgOpen
        fgFlowGroup.expanded = view.flowOpen
        tab = view.tab
        inspFlick.contentY = view.scroll
    }
    function showOnboardingStep(step) {
        const changedTab = tab !== step.tab
        tab = step.tab
        if (step.target === "fg" || step.target === "dedup") fgCard.open = true
        if (step.target === "dedup") fgFlowGroup.expanded = true
        if (changedTab || step.target === "fg") inspFlick.contentY = inspFlick.originY
    }
    function onboardingTarget(key) {
        if (key === "fg") return { item: insp }
        if (key === "timing") return { item: meters }
        const items = { "sr": srCard.headerItem, "nr": nrStage.headerItem,
                        "hdr": hdrCard.headerItem, "dedup": dedupRow }
        return { item: items[key], viewport: inspFlick }
    }
    readonly property bool hdrMeterObserved: visible && tab === "display" && displayCol.hdrMeterObserved
    onHdrMeterObservedChanged: veyra.observeHdrCoverage(hdrMeterObserved)
    function overlayContains(x, y) {
        const hit = item => x >= item.x && x <= item.x + item.width && y >= item.y && y <= item.y + item.height
        return overlay && hit(insp)
    }
    // Leaving the page (or switching to the node editor) disarms region drawing;
    // showing it replays the GPU bars' staggered entrance (M27).
    onVisibleChanged: {
        if (!visible && !onboardingActive && veyra.protectionDrawShape.length > 0) veyra.beginProtectionDraw("")
        if (visible) armBars()
    }

    // M27 .bar u: width 0 -> value over .8s --spring-soft, bar i starting at
    // 120 + i*60 ms after the page shows; later readings move without the delay.
    property bool barsArmed: false
    property bool barsSettled: false
    function armBars() { barsSettled = false; barsArmed = false; barsArmTimer.restart() }
    Timer { id: barsArmTimer; interval: 16; onTriggered: { root.barsArmed = true; barsSettleTimer.restart() } }
    Timer { id: barsSettleTimer; interval: 1600; onTriggered: root.barsSettled = true }
    Component.onCompleted: {
        armBars()
        syncExpandedMetersHeight(true)
        metersShownStable = root.onboardingActive || pictureSpace >= metersHeight + metersGap + 80
    }

    // M31: switching tabs redraws the tab's cards one after another
    // (pages-pro.js render(true): 460 ms, i*30 ms, y 10).
    Component { id: staggerComp; VRise.Stagger {} }
    function stagger(col, step, span, dy) {
        if (Theme.reduced || onboardingActive || !col) return
        let i = 0
        for (let k = 0; k < col.children.length; ++k) {
            const c = col.children[k]
            if (!c.visible || c.motionDy === undefined) continue
            staggerComp.createObject(root, { target: c, delay: i * step, span: span, dy: dy }).start()
            ++i
        }
    }
    onTabChanged: Qt.callLater(() => stagger(tab === "quality" ? qualityCol : tab === "fg" ? fgCol
                                           : tab === "color" ? colourPanel.sectionColumn
                                           : tab === "audio" ? audioCol : displayCol, 30, 460, 10))

    // M30: the NR layer card that was just added pops in; the number is reset
    // shortly after so a later rebuild of the list does not pop it again.
    property int popLayer: -1
    property int popBeauty: -1
    Timer { id: popReset; interval: 900; onTriggered: { root.popLayer = -1; root.popBeauty = -1 } }
    function markPop(number) { popLayer = number; popReset.restart() }
    function markBeautyPop(number) { popBeauty = number; popReset.restart() }

    // Design's st.tab: quality / fg / color / audio / display.
    property string tab: "quality"
    property int selectedEffect: -1
    // The list cards in processing order. Smart SR runs anti-aliasing behind the
    // SR / NR / beauty group instead of in front of SR (compileChainExecutionPlan).
    readonly property bool smartSrOrder: veyra.smartSrRunning === true && veyra.nodeMode !== 1
    function processingOrder(chain, smartSr) {
        if (!smartSr) return chain
        const last = ["video-hdr", "exclusion", "frame-generation"]
        const rest = chain.filter(n => n.type !== "aa")
        let at = rest.findIndex(n => last.indexOf(n.type) >= 0)
        if (at < 0) at = rest.length
        return rest.slice(0, at).concat(chain.filter(n => n.type === "aa"), rest.slice(at))
    }
    // 处理顺序 "点击定位": switch to the chip's tab, open its card and scroll
    // the inspector so the card sits at the top.
    function locateNode(chip) {
        selectedEffect = chip.index
        let target = ""
        if (chip.type === "frame-generation") { tab = "fg"; target = "list-fg-group" }
        else if (chip.type === "color") { tab = "color"; target = "" }
        else {
            tab = "quality"
            if (chip.type === "sr") target = "list-sr"
            else if (chip.type === "aa") target = "list-anti-alias"
            else if (chip.type === "video-denoise") target = "list-video-denoise"
            else if (chip.type === "video-hdr") target = "list-video-hdr"
            else if (chip.type === "protection") { nrStage.open = true; target = "list-global-protection" }
            else if (chip.type === "beauty") {
                beautyStage.open = true
                let ordinal = 0
                for (const n of veyra.chain) { if (n.type === "beauty") ++ordinal; if (n.index === chip.index) break }
                target = "beauty-card-" + ordinal
            }
            else if (chip.type === "nr") {
                nrStage.open = true
                let ordinal = 0
                for (const n of veyra.chain) { if (n.type === "nr") ++ordinal; if (n.index === chip.index) break }
                target = "nr-card-" + ordinal
            }
        }
        Qt.callLater(() => {
            const find = item => {
                if (!item) return null
                if (target.length > 0 && item.objectName === target) return item
                for (let i = 0; i < item.children.length; ++i) { const r = find(item.children[i]); if (r) return r }
                return null
            }
            const card = target.length > 0 ? find(body) : null
            if (card && card.open !== undefined) card.open = true
            if (card && card.flash !== undefined) card.flash()
            const y = card ? card.mapToItem(body, 0, 0).y - 4 : 0
            inspFlick.contentY = Math.max(0, Math.min(y, Math.max(0, inspFlick.contentHeight - inspFlick.height)))
        })
    }
    onSelectedEffectChanged: {
        veyra.selectedNrLayer = selectedEffect
        veyra.selectedColourLayer = selectedEffect
    }

    // The NR layer card wraps the shared editor (NrLayerEditor.qml).
    // 显示同步 and 输出上限 (1.4.4 PresentationSettings), shared by the list 补帧
    // page and the node editor's output box (ProPage.PresentationRows).
    component PresentationRows: ProPresentationRows {}    // A performance orb: a ring filled to `fraction` (green under 70 %, amber
    // under 100 %, red above), the value in the middle, the label under it.
    // Shared with the node page as ProPage.PerfOrb.
    component PerfOrb: ProPerfOrb {}
    // The three orbs every performance readout shows: total processing time
    // against the source frame budget, GPU utilization, and whether the output
    // keeps up with its target rate.
    component PerfOrbs: ProPerfOrbs {}
    // The status light: 1.4.4's 当前状态 (正常 / 补帧调度降档 / 输出未达标 /
    // 输入帧率不足 …) as a glowing strip with the detail beside it.
    component StatusLight: ProStatusLight {}

    component StatusSummary: ProStatusSummary {}

    component NrLayerCard: VAccordion {
        id: card
        required property var layerData
        property int layerNumber: 1
        property int layerCount: 1
        property bool nrFirst: false
        signal edited(int nodeIndex, string key, double amount)
        signal enabledEdited(int nodeIndex, bool enabled)
        signal duplicateRequested(int nodeIndex)
        signal removeRequested(int nodeIndex)
        signal resetRequested(int nodeIndex)
        signal orderEdited(bool enabled)
        objectName: "nr-card-" + layerNumber
        Layout.fillWidth: true
        glyph: "wand"; hue: Theme.accent
        compactHeader: true
        popIn: layerNumber === root.popLayer
        title: (layerData.residualStack ? qsTr("NR 残差层 ") : qsTr("NR 层 ")) + layerNumber
        // .lnum: the layer number where a stage card has its icon.
        headerLeadingActions: Rectangle {
            implicitWidth: 22; implicitHeight: 22; radius: 7
            color: Qt.rgba(1, 138 / 255, 61 / 255, 0.16)
            Text {
                anchors.centerIn: parent
                text: card.layerNumber
                color: Theme.accent
                font.family: Theme.fontMono; font.pixelSize: 11
                font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
            }
        }
        headerActions: VButton {
            objectName: "nr-card-more-" + card.layerNumber
            icon: true; ghost: true; iconName: "dup"
            implicitWidth: 26; implicitHeight: 26
            tip: qsTr("复制 · 恢复默认 · 删除")
            onClicked: { nrLayerMenu.layer = card; nrLayerMenu.openAt(this, "down") }
        }
        readonly property var timing: veyra.nodeTimings[String(layerData.id)] || ({})
        readonly property string timingText: timing.state === "measured" ? timing.ms.toFixed(2) + " ms"
                                           : timing.state === "pending" ? (root.nrWarmingUp && layerData.runtime === 4 ? qsTr("准备中") : qsTr("等待样本"))
                                           : timing.state === "failed" ? qsTr("启用失败") : ""
        summary: (layerData.residualStack ? qsTr("叠加强度 ") + layerData.stackStrength.toFixed(2)
                                        : nrEditor.sizeLabel + qsTr(" · 强度 ") + layerData.intensity.toFixed(2))
                 + (layerData.enabled && (!layerData.residualStack || layerData.stackHasBase)
                    ? (timingText.length > 0 ? " · " + timingText : "") : qsTr(" · 已旁路"))
        on: layerData.enabled
        onToggled: on => enabledEdited(layerData.index, on)
        NrLayerEditor {
            id: nrEditor
            Layout.fillWidth: true
            layerData: card.layerData
            layerCount: card.layerCount
            nrFirst: card.nrFirst
            onEdited: (i, k, v) => card.edited(i, k, v)
            onDuplicateRequested: i => card.duplicateRequested(i)
            onRemoveRequested: i => card.removeRequested(i)
            onResetRequested: i => card.resetRequested(i)
            onOrderEdited: e => card.orderEdited(e)
            onOpenTuningRequested: (i, tab) => root.requestNrTuning(i, tab)
        }
    }

    // A beauty layer: the shared editor (BeautyEditor.qml) under a numbered header.
    component BeautyLayerCard: VAccordion {
        id: card
        required property var layerData
        property int layerNumber: 1
        objectName: "beauty-card-" + layerNumber
        Layout.fillWidth: true
        glyph: "heart"; hue: "#FF8FBF"
        compactHeader: true
        popIn: layerNumber === root.popBeauty
        title: qsTr("美颜层 ") + layerNumber
        headerLeadingActions: Rectangle {
            implicitWidth: 22; implicitHeight: 22; radius: 7
            color: Qt.rgba(1, 143 / 255, 191 / 255, 0.16)
            Text {
                anchors.centerIn: parent
                text: card.layerNumber
                color: "#FF8FBF"
                font.family: Theme.fontMono; font.pixelSize: 11
                font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
            }
        }
        headerActions: RowLayout {
            spacing: 2
            VButton {
                objectName: "beauty-card-more-" + card.layerNumber
                icon: true; ghost: true; iconName: "dup"
                implicitWidth: 26; implicitHeight: 26
                tip: qsTr("复制 · 移动 · 恢复默认 · 删除")
                onClicked: { beautyLayerMenu.layer = card; beautyLayerMenu.openAt(this, "down") }
            }
            VButton {
                objectName: "beauty-card-delete-" + card.layerNumber
                icon: true; ghost: true; iconName: "trash"
                implicitWidth: 26; implicitHeight: 26
                tip: qsTr("删除这一层")
                onClicked: root.confirmRemoveLayer(card,
                                                   () => veyra.removeEffect(card.layerData.index))
            }
        }
        readonly property var timing: veyra.nodeTimings[String(layerData.index + 2)] || ({})
        readonly property string timingText: timing.state === "measured" ? timing.ms.toFixed(2) + " ms"
                                           : timing.state === "pending" ? qsTr("等待样本") : ""
        summary: layerData.summary + (layerData.enabled && timingText.length > 0 ? " · " + timingText : "")
        on: layerData.enabled
        onToggled: on => veyra.setBeautyParameterAt(layerData.index, "enabled", on ? 1 : 0)
        BeautyEditor {
            Layout.fillWidth: true
            namePrefix: "list-beauty-" + card.layerNumber
            params: card.layerData
            showDetection: false
            onEdited: (key, amount) => veyra.setBeautyParameterAt(card.layerData.index, key, amount)
            onPresetPicked: preset => veyra.applyBeautyPreset(card.layerData.index, preset)
        }
    }

    // .addlayer: the dashed button at the bottom of a layered stage (NR, beauty).
    component AddLayerButton: ProAddLayerButton {}

    // Source and output belong together; the transport stays clear for seeking.
    Item {
        id: head
        objectName: "pro-header"
        visible: !root.overlay
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        anchors.topMargin: 14 + root.topChromeInset
        FontMetrics { id: actionMetrics; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.Medium }
        readonly property real expandedActionsWidth:
            modeSwitch.implicitWidth
            + (25 + 24 + actionMetrics.advanceWidth(qsTr("截图")))
            + (9 + 7 + 24 + actionMetrics.advanceWidth(recordLabel.text))
            + (actionMetrics.advanceWidth(qsTr("虚拟摄像机")) + 6 + 34)
            + (actionMetrics.advanceWidth(qsTr("即时回放")) + 6 + 34)
            + (veyra.replayEnabled ? (25 + 24 + actionMetrics.advanceWidth(replayBtn.text) + 8) : 0)
            + 32 + (root.controllerPanelAvailable ? 40 : 0) + 32
            + (25 + 24 + actionMetrics.advanceWidth(qsTr("自动配置")))
            + (68 + Math.min(180, actionMetrics.advanceWidth(presetBtn.text)))
            + 8 * 8
        readonly property bool compactActions: width < 1080 || width - expandedActionsWidth < 400
        readonly property bool compact: width < 972 || width - headActions.implicitWidth < 320
        height: compact ? 72 : 32

        RowLayout {
            id: sourceInfo
            objectName: "pro-source-info"
            anchors.left: parent.left
            anchors.top: parent.top
            width: head.compact ? head.width : Math.max(0, head.width - actionViewport.width - 16)
            height: 32
            spacing: 8
            clip: true
            readonly property real loadingSpace: sourceLoading.visible ? sourceLoading.implicitWidth + spacing : 0
            // Reserve a readable floor for sourceBtn (68px chrome + 96px text), full formatTag, loading, and trailing spacer before showing outputTag.
            readonly property real minFormatSpace: formatTag.visible ? formatTag.implicitWidth + spacing : 0
            readonly property real outputNeededWidth: 164 + minFormatSpace + loadingSpace + spacing + outputTag.implicitWidth + spacing
            readonly property real reservedOtherFull:
                (formatTag.visible ? formatTag.implicitWidth + spacing : 0)
                + loadingSpace
                + (outputTag.visible ? outputTag.implicitWidth + spacing : 0)
                + spacing
            readonly property real maxPossibleSourceText: Math.max(0, width - 68 - loadingSpace
                - (outputTag.visible ? outputTag.implicitWidth + spacing : 0)
                - (formatTag.visible ? spacing : 0) - spacing)
            readonly property real sourceFloor: Math.max(32, Math.min(96, maxPossibleSourceText))

            // pages-pro.js data-srcbtn: what is playing, with a chevron for the menu.
            VButton {
                id: sourceBtn
                objectName: "pro-source-button"
                iconName: veyra.sourceKind === "ps5" ? "gamepad" : veyra.sourceKind === "moonlight" ? "cast" : veyra.sourceKind === "xbox" ? "gamepad" : veyra.sourceKind === "screen" ? "monitor"
                        : veyra.sourceKind === "image" ? "image" : veyra.sourceKind === "file" ? "film" : "video"
                text: veyra.sourceTitle.length > 0 ? veyra.sourceTitle : qsTr("片源")
                tip: text
                maxTextWidth: Math.max(sourceInfo.sourceFloor,
                    Math.min(260, sourceInfo.width - 68 - sourceInfo.reservedOtherFull))
                Layout.maximumWidth: Math.max(68, sourceInfo.width)
                trailingIcon: "down"
                onClicked: sourceMenu.openAt(this, "down")
            }
            // "1080p60 · YUY2 · SDR": reported values only.
            VTag {
                id: formatTag
                objectName: "pro-format-tag"
                text: veyra.sourceFormatText.length > 0 ? veyra.sourceFormatText : qsTr("未打开")
                visible: veyra.openingSource !== true || veyra.sourceFormatText.length > 0
                elideText: true
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: implicitWidth
                Layout.maximumWidth: implicitWidth
                ToolTip.visible: formatHover.hovered && formatTag.truncated
                ToolTip.text: text
                HoverHandler { id: formatHover }
            }
            Item {
                id: sourceLoading
                objectName: "pro-source-loading"
                visible: veyra.openingSource === true || veyra.captureEnhancementLoading === true
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: Math.max(68, Math.min(144, loadingLabel.implicitWidth, sourceInfo.width * 0.36))
                implicitHeight: loadingLabel.implicitHeight + 3 + loadingProgress.height

                Text {
                    id: loadingLabel
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    text: veyra.captureEnhancementLoading === true ? qsTr("正在准备增强") : qsTr("正在打开")
                    color: Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                Basic.ProgressBar {
                    id: loadingProgress
                    objectName: "pro-source-loading-progress"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 4
                    padding: 0
                    indeterminate: true
                    Accessible.name: loadingLabel.text
                    background: Rectangle { radius: 2; color: Theme.stroke2 }
                    contentItem: Item {
                        clip: true
                        Rectangle {
                            width: parent.width * 0.42
                            height: parent.height
                            radius: 2
                            color: Theme.accent
                            x: Theme.reduced ? (parent.width - width) / 2
                                             : travel * (parent.width + width) - width
                            property real travel: 0
                            NumberAnimation on travel {
                                from: 0; to: 1
                                duration: 1450
                                loops: Animation.Infinite
                                running: loadingProgress.visible && !Theme.reduced
                            }
                        }
                    }
                }
                ToolTip.visible: loadingHover.hovered && loadingLabel.truncated
                ToolTip.text: loadingLabel.text
                HoverHandler { id: loadingHover }
            }
            VTag {
                id: outputTag
                objectName: "pro-output-summary"
                visible: veyra.outputSummary.length > 0
                    && sourceInfo.width >= sourceInfo.outputNeededWidth
                text: qsTr("输出 ") + veyra.outputSummary.replace("x", "×")
                elideText: true
                Layout.minimumWidth: 0
                Layout.maximumWidth: implicitWidth
                ToolTip.visible: outputHover.hovered && outputTag.truncated
                ToolTip.text: text
                HoverHandler { id: outputHover }
            }
            Item { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 0 }
        }

        Flickable {
            id: actionViewport
            objectName: "pro-header-actions"
            anchors.right: parent.right
            y: head.compact ? 40 : 0
            width: Math.min(head.width, headActions.implicitWidth)
            height: 32
            contentWidth: headActions.implicitWidth
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            interactive: contentWidth > width
            boundsBehavior: Flickable.StopAtBounds
            clip: interactive
            ScrollBar.horizontal: VScrollBar { }
        }
        RowLayout {
            id: headActions
            parent: actionViewport.contentItem
            width: implicitWidth
            height: actionViewport.height
            spacing: 8

            // View toggle. Choosing 节点 asks first, because switching rebuilds the
            // whole processing chain (design note: 切换需要确认，会重建处理链).
            VSeg {
                id: modeSwitch
                objectName: "pro-mode-switch"
                options: [{ id: "list", label: qsTr("列表"), icon: "list" }, { id: "node", label: qsTr("节点"), icon: "nodes" }]
                current: veyra.nodeMode === 1 ? "node" : "list"
                onPicked: id => {
                    const target = id === "node" ? 1 : 0
                    if (target === veyra.nodeMode) { if (target === 1) root.requestPage("node"); return }
                    switchDialog.targetMode = target
                    switchDialog.open()
                }
            }
            VButton {
                id: screenshotButton
                objectName: "pro-screenshot"
                iconName: "camera"
                text: head.compactActions ? "" : qsTr("截图")
                icon: head.compactActions
                tip: qsTr("截图")
                Accessible.name: screenshotButton.tip
                onClicked: veyra.takeScreenshot()
            }
            // A paused fullscreen recording can be resumed after leaving fullscreen.
            VButton {
                objectName: "pro-record-resume"
                Layout.alignment: Qt.AlignVCenter
                visible: recordControl.paused
                icon: true
                iconName: "play"
                tip: qsTr("继续录制")
                Accessible.name: tip
                onClicked: veyra.setRecordingPaused(false)
            }
            // Recording: the red dot pulses while the file is open, and a
            // three second countdown runs before the engine is asked to open
            // it. The countdown is an interface animation; the file itself is
            // owned by the engine. The header row is a layout, so this control
            // uses Layout.alignment instead of anchors.
            Rectangle {
                id: recordControl
                objectName: "pro-record-control"
                Layout.alignment: Qt.AlignVCenter
                Layout.preferredWidth: recordRow.implicitWidth + 24
                Layout.preferredHeight: Theme.ctlHeight
                implicitWidth: recordRow.implicitWidth + 24
                implicitHeight: Theme.ctlHeight
                radius: Theme.rCtl
                color: recordMouse.containsMouse ? Theme.card3 : Theme.card2
                border.width: 1
                border.color: (veyra.recording || recordControl.countdown > 0) ? Theme.err : Theme.stroke2
                property int countdown: 0
                readonly property bool paused: !!(veyra.recording && veyra.recordingState && veyra.recordingState.paused)
                // Elapsed recording time, m:ss (h:mm:ss after an hour).
                readonly property string elapsed: {
                    const total = Math.max(0, Math.floor((veyra.recordingState && veyra.recordingState.seconds) || 0))
                    const h = Math.floor(total / 3600), m = Math.floor(total / 60) % 60, s = total % 60
                    const two = n => (n < 10 ? "0" : "") + n
                    return h > 0 ? h + ":" + two(m) + ":" + two(s) : two(m) + ":" + two(s)
                }
                readonly property bool saving: !veyra.recording && !!(veyra.recordingState && veyra.recordingState.finishing)
                Behavior on color { ColorAnimation { duration: Theme.d(Theme.durFast) } }
                Behavior on border.color { ColorAnimation { duration: Theme.d(Theme.durFast) } }

                Row {
                    id: recordRow
                    anchors.centerIn: parent
                    spacing: 7
                    Rectangle {
                        id: recordDot
                        width: 9; height: 9; radius: 4.5
                        anchors.verticalCenter: parent.verticalCenter
                        color: recordControl.paused ? "#e6a43c" : Theme.err
                        SequentialAnimation on opacity {
                            running: recordDot.visible && !Theme.reduced && !recordControl.paused && (veyra.recording || recordControl.countdown > 0)
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.25; duration: veyra.recording ? 700 : 380; easing.type: Easing.InOutQuad }
                            NumberAnimation { to: 1.0; duration: veyra.recording ? 700 : 380; easing.type: Easing.InOutQuad }
                        }
                    }
                    Text {
                        id: recordLabel
                        width: head.compactActions ? Math.min(96, implicitWidth) : implicitWidth
                        elide: Text.ElideRight
                        anchors.verticalCenter: parent.verticalCenter
                        text: recordControl.countdown > 0 ? qsTr("录制 %1 秒").arg(recordControl.countdown)
                              : veyra.recording ? qsTr("停止 %1").arg(recordControl.elapsed)
                              : recordControl.saving ? qsTr("保存中…") : qsTr("录制")
                        color: Theme.t1
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        font.weight: Font.Medium
                    }
                }
                ToolTip.visible: recordMouse.containsMouse && recordLabel.truncated
                ToolTip.text: recordLabel.text
                MouseArea {
                    id: recordMouse
                    objectName: "pro-record-mouse"
                    anchors.fill: parent
                    enabled: !!veyra.hasSource && !recordControl.saving
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (veyra.recording) { veyra.stopRecording("pro-button"); recordControl.countdown = 0; recordTick.stop(); return }
                        if (recordControl.countdown > 0) { recordControl.countdown = 0; recordTick.stop(); return }
                        recordControl.countdown = 3
                        recordTick.restart()
                    }
                }
                // The countdown number pops on every tick.
                NumberAnimation {
                    id: recordPop
                    target: recordLabel
                    property: "scale"
                    from: 1.18
                    to: 1.0
                    duration: Theme.d(Theme.durFast)
                    easing: Theme.spring
                }
                Timer {
                    id: recordTick
                    interval: 1000
                    repeat: true
                    onTriggered: {
                        if (!veyra.hasSource) { recordControl.countdown = 0; stop(); return }
                        recordControl.countdown -= 1
                        recordPop.restart()
                        if (recordControl.countdown <= 0) {
                            recordControl.countdown = 0
                            recordTick.stop()
                            veyra.startRecording("pro-button")
                        }
                    }
                }
            }
            RowLayout {
                objectName: "pro-virtual-camera-control"
                Layout.alignment: Qt.AlignVCenter
                spacing: 6
                VIcon { visible: head.compactActions; name: "video"; size: 14 }
                Text {
                    visible: !head.compactActions
                    text: qsTr("虚拟摄像机")
                    color: veyra.virtualCameraEnabled ? Theme.accent : Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsBody
                }
                VSwitch {
                    objectName: "pro-virtual-camera-toggle"
                    checked: veyra.virtualCameraEnabled
                    onToggled: enabled => veyra.setVirtualCameraEnabled(enabled)
                }
                HoverHandler { id: cameraHover }
                ToolTip.visible: head.compactActions && cameraHover.hovered
                ToolTip.text: qsTr("虚拟摄像机")
            }
            RowLayout {
                objectName: "pro-replay-control"
                Layout.alignment: Qt.AlignVCenter
                spacing: 6
                VIcon { visible: head.compactActions; name: "clock"; size: 14 }
                Text {
                    visible: !head.compactActions
                    text: qsTr("即时回放")
                    color: Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsBody
                }
                VSwitch {
                    objectName: "pro-replay-toggle"
                    checked: veyra.replayEnabled
                    onToggled: checked => veyra.setPreference("replayEnabled", checked)
                }
                HoverHandler { id: replayHover }
                ToolTip.visible: head.compactActions && replayHover.hovered
                ToolTip.text: qsTr("即时回放")
            }
            // Instant replay (#103): while the buffer is on, the time it holds;
            // a click saves it, as the replay shortcut does.
            VButton {
                id: replayBtn
                objectName: "pro-replay-save"
                visible: veyra.replayEnabled
                readonly property var replay: veyra.replayState || ({})
                readonly property int held: Math.max(0, replay.seconds || 0)
                iconName: "clock"
                text: replay.saving ? qsTr("保存中…")
                      : qsTr("回放 %1").arg(Math.floor(held / 60) + ":" + (held % 60 < 10 ? "0" : "") + held % 60)
                tip: qsTr("保存最近的画面和声音（%1）").arg(veyra.shortcuts.replay || qsTr("未设置快捷键"))
                maxTextWidth: head.compactActions ? 84 : 0
                enabled: !replay.saving && held > 0
                onClicked: veyra.saveReplay("pro-button")
            }
            VButton {
                objectName: "pro-record-settings"
                icon: true; ghost: true; iconName: "settings"
                tip: qsTr("录制、回放与虚拟摄像机设置")
                onClicked: root.requestSettingsSection("record")
            }
            ControllerPanelButton {
                objectName: "pro-controller-panel"
                visible: root.controllerPanelAvailable
                icon: true
                iconName: "gamepad"
                ghost: !root.controllerPanelOpen
                tip: qsTr("手柄控制与键鼠映射（Ctrl+Alt+F1）")
                onClicked: root.requestControllerPanel()
            }
            VButton {
                objectName: "pro-guide"
                icon: true; ghost: true; iconName: "info"
                tip: qsTr("画质与采集速查指南")
                onClicked: root.requestGuide()
            }
            VButton {
                objectName: "pro-autotune"
                iconName: "sparkles"
                text: head.compactActions ? "" : qsTr("自动配置")
                icon: head.compactActions
                tip: qsTr("自动配置：实际跑几套补帧方案，按结果推荐")
                onClicked: root.requestDialog("autotune")
            }
            VButton {
                id: presetBtn
                iconName: "layers"
                trailingIcon: "down"
                text: qsTr("预设：") + veyra.currentPresetName
                tip: text
                maxTextWidth: head.compactActions ? 110 : 180
                onClicked: presetMenu.openAt(this, "down")
            }
        }
    }

    // One geometry contract for this layout and Main's native video HWND.
    // These are available before the first layout pass when a source is opened.
    readonly property bool metersCollapsed: !root.onboardingActive && !!veyra.preferences.proMetersCollapsed
    readonly property real videoColumnWidth: Math.max(1, root.width - root.inspectorWidth - 14 * 2 - 10)
    // Reserve the network row's three lines up front. A changing download
    // speed must not resize the native preview when the text wraps.
    readonly property real metersBaseHeight: veyra.networkActive && videoColumnWidth >= 850 ? 230 : 176
    readonly property real rawExpandedMetersHeight: Math.max(
        metersBaseHeight,
        stageGrid.implicitHeight > 0 ? Math.ceil(stageGrid.implicitHeight + 66) : metersBaseHeight)
    // Hysteretic expanded meters height + show/hide gate (#548): prevents
    // transient stage-row changes or boundary layout feedback from oscillating
    // the video viewport height (e.g. 482 <-> 446 px) and triggering swapchain resizes.
    property real stableExpandedMetersHeight: 176
    Timer {
        id: metersShrinkTimer
        interval: 600
        onTriggered: {
            if (root.rawExpandedMetersHeight < root.stableExpandedMetersHeight)
                root.stableExpandedMetersHeight = root.rawExpandedMetersHeight
            root.updateShowMetersStable()
        }
    }
    function syncExpandedMetersHeight(immediate) {
        const raw = rawExpandedMetersHeight
        if (immediate || raw >= stableExpandedMetersHeight) {
            metersShrinkTimer.stop()
            if (stableExpandedMetersHeight !== raw) stableExpandedMetersHeight = raw
        } else {
            metersShrinkTimer.restart()
        }
    }
    onRawExpandedMetersHeightChanged: syncExpandedMetersHeight(false)
    onVideoColumnWidthChanged: syncExpandedMetersHeight(true)
    onMetersBaseHeightChanged: syncExpandedMetersHeight(true)
    readonly property real expandedMetersHeight: Math.max(metersBaseHeight, stableExpandedMetersHeight)
    readonly property real compactMetersHeight: 56
    readonly property real metersGap: 12
    readonly property real metersHeight: metersCollapsed ? compactMetersHeight : expandedMetersHeight
    readonly property real pictureSpace: root.height - 14 * 2 - root.topChromeInset - head.height - 10 - transport.height
    property bool metersShownStable: true
    readonly property real metersShowHysteresis: 24
    function updateShowMetersStable() {
        if (root.onboardingActive) {
            if (!metersShownStable) metersShownStable = true
            return
        }
        const threshold = metersHeight + metersGap + 80
        const next = metersShownStable
            ? (pictureSpace >= threshold - metersShowHysteresis)
            : (pictureSpace >= threshold + metersShowHysteresis)
        if (metersShownStable !== next) metersShownStable = next
    }
    onPictureSpaceChanged: updateShowMetersStable()
    onMetersHeightChanged: updateShowMetersStable()
    onOnboardingActiveChanged: updateShowMetersStable()
    readonly property bool showMeters: root.onboardingActive || metersShownStable
    readonly property real videoCardHeight: Math.max(transport.height + 1,
        pictureSpace + transport.height - (showMeters ? metersHeight + metersGap : 0))
    readonly property rect videoViewport: Qt.rect(14, 14 + root.topChromeInset + head.height + 10,
        root.videoColumnWidth, root.videoCardHeight - transport.height)

    // --- video + transport bar -------------------------------------------
    Rectangle {
        id: vwrap
        visible: !root.overlay
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.top: head.bottom
        anchors.topMargin: 10
        width: root.videoColumnWidth
        height: root.videoCardHeight
        radius: Theme.rCard
        color: Theme.card
        border.width: 1
        border.color: Theme.stroke
        clip: true

        // The native video window sits over the top of this; the bar is its foot.
        Item {
            id: videoArea
            objectName: "videoArea"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: parent.height - transport.height
            // Drawing an NR protection region: the native video window lets the
            // pointer through, so this catches the drag; the outline itself is
            // drawn by the bridge on a layered child of the video window.
            MouseArea {
                id: protectionDraw
                objectName: "pro-protection-draw"
                anchors.fill: parent
                enabled: false // Main.qml owns mask input on every page and in fullscreen.
                visible: enabled
                cursorShape: Qt.CrossCursor
                preventStealing: true
                property point start
                // Fractions of the video host, whatever the page layout is.
                function hostFraction(x, y) {
                    const content = protectionDraw.Window.contentItem
                    let host = null
                    for (let i = 0; content && i < content.children.length; ++i)
                        if (content.children[i].objectName === "videoHost") host = content.children[i]
                    const p = protectionDraw.mapToItem(content, x, y)
                    if (!host || host.width <= 0 || host.height <= 0) return Qt.point(x / width, y / height)
                    return Qt.point((p.x - host.x) / host.width, (p.y - host.y) / host.height)
                }
                onPressed: mouse => { start = hostFraction(mouse.x, mouse.y) }
                onPositionChanged: mouse => {
                    const p = hostFraction(mouse.x, mouse.y)
                    veyra.updateProtectionDraw(start.x, start.y, p.x, p.y)
                }
                onReleased: mouse => {
                    const p = hostFraction(mouse.x, mouse.y)
                    veyra.commitProtectionDraw(start.x, start.y, p.x, p.y)
                }
            }
            // 分屏对比: drag the divider (the presenter draws it) across the picture.
            MouseArea {
                objectName: "pro-compare-drag"
                anchors.fill: parent
                enabled: veyra.compareMode === 2 && veyra.protectionDrawShape.length === 0
                visible: enabled
                cursorShape: Qt.SplitHCursor
                preventStealing: true
                function drag(mouse) { veyra.setCompareSplitAt(protectionDraw.hostFraction(mouse.x, mouse.y).x) }
                onPressed: mouse => drag(mouse)
                onPositionChanged: mouse => { if (pressed) drag(mouse) }
            }
            Shortcut {
                sequence: "Escape"
                enabled: root.visible && !root.onboardingActive && (!root.shell || !root.shell.fullscreen) &&
                         veyra.protectionDrawShape.length > 0
                onActivated: veyra.beginProtectionDraw("")
            }
            Text {
                anchors.centerIn: parent
                visible: !veyra.hasSource && !proOnlineFailureCard.visible
                text: veyra.statusText
                color: Theme.t3
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsH3
            }
            Rectangle {
                id: proOnlineFailureCard
                objectName: "pro-online-failure-card"
                readonly property var onlineState: veyra.onlineStreamState || ({})
                visible: !!(onlineState.failed && !veyra.running && !veyra.openingSource && !onlineState.resolving)
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 460)
                implicitHeight: failCardCol.implicitHeight + 28
                radius: 12
                color: Theme.card
                border.width: 1
                border.color: Theme.err
                ColumnLayout {
                    id: failCardCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 14
                    spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        VTag {
                            objectName: "pro-online-failure-platform"
                            kind: "err"
                            text: (proOnlineFailureCard.onlineState && proOnlineFailureCard.onlineState.lastPlatformLabel) || qsTr("在线播放")
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("在线视频播放失败")
                            color: Theme.t1
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsH3
                            font.weight: Font.DemiBold
                            font.variableAxes: Theme.axesDemiBold
                            elide: Text.ElideRight
                        }
                        VButton {
                            objectName: "pro-online-failure-dismiss"
                            icon: true
                            ghost: true
                            iconName: "x"
                            implicitWidth: 26
                            implicitHeight: 26
                            tip: qsTr("关闭提示")
                            onClicked: if (typeof veyra.dismissOnlineError === "function") veyra.dismissOnlineError()
                        }
                    }
                    Text {
                        objectName: "pro-online-failure-reason"
                        Layout.fillWidth: true
                        text: (proOnlineFailureCard.onlineState && proOnlineFailureCard.onlineState.lastError) || veyra.statusText
                        wrapMode: Text.Wrap
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                    }
                    Text {
                        objectName: "pro-online-failure-url"
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: (proOnlineFailureCard.onlineState && proOnlineFailureCard.onlineState.lastUrl) || ""
                        elide: Text.ElideMiddle
                        color: Theme.t3
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.fsSmall
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        VButton {
                            objectName: "pro-online-failure-retry"
                            primary: true
                            iconName: "refresh"
                            text: qsTr("重试")
                            enabled: !!(proOnlineFailureCard.onlineState && proOnlineFailureCard.onlineState.canRetry)
                            onClicked: if (typeof veyra.retryLastOnlineStream === "function") veyra.retryLastOnlineStream()
                        }
                        VButton {
                            objectName: "pro-online-failure-edit"
                            ghost: true
                            iconName: "cast"
                            text: qsTr("修改地址")
                            onClicked: root.requestDialog("network")
                        }
                        Item { Layout.fillWidth: true }
                    }
                }
            }
        }

        // Transport controls; source/output details are in the header.
        Item {
            id: transport
            objectName: "pro-transport"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            readonly property bool compact: width < 520
            height: compact ? 68 : 34
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            RowLayout {
                id: transportRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.rightMargin: transport.compact ? 0 : playbackActions.width + 10
                height: 34
                spacing: 10
                readonly property bool canZapChannel: typeof veyra !== "undefined" && veyra
                    && veyra.sourceKind === "url"
                    && veyra.playlist && veyra.playlist.count > 1 && veyra.playlist.currentIndex >= 0
                Item {
                    visible: (veyra.timelineSeekable && !veyra.liveTimeshift.available) || transportRow.canZapChannel
                    implicitWidth: 22; implicitHeight: 28
                    VIcon { anchors.centerIn: parent; name: "skipback"; size: 13; color: prevHover.hovered ? Theme.t1 : Theme.t2 }
                    HoverHandler { id: prevHover; cursorShape: Qt.PointingHandCursor }
                    ToolTip.visible: prevHover.hovered; ToolTip.text: transportRow.canZapChannel ? qsTr("上一频道") : qsTr("上一集"); ToolTip.delay: 350
                    TapHandler { onTapped: veyra.playAdjacentTrack(-1) }
                }
                Item {
                    implicitWidth: 28; implicitHeight: 28
                    VIcon {
                        anchors.centerIn: parent
                        name: (veyra.running && !veyra.paused) ? "pause" : "play"
                        color: Theme.t2
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: veyra.togglePlayPause() }
                }
                Ps5StreamStopButton {
                    backend: veyra
                    implicitWidth: 28; implicitHeight: 28
                    onRequestStop: root.requestDialog("ps5-stop")
                }
                Item {
                    visible: (veyra.timelineSeekable && !veyra.liveTimeshift.available) || transportRow.canZapChannel
                    implicitWidth: 22; implicitHeight: 28
                    VIcon { anchors.centerIn: parent; name: "skipfwd"; size: 13; color: nextHover.hovered ? Theme.t1 : Theme.t2 }
                    HoverHandler { id: nextHover; cursorShape: Qt.PointingHandCursor }
                    ToolTip.visible: nextHover.hovered; ToolTip.text: transportRow.canZapChannel ? qsTr("下一频道") : qsTr("下一集"); ToolTip.delay: 350
                    TapHandler { onTapped: veyra.playAdjacentTrack(1) }
                }
                Text {
                    text: veyra.positionText
                    color: Theme.t2
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.fsSmall
                }
                Item {
                    id: proSeekArea
                    objectName: "pro-seek"
                    Layout.fillWidth: true
                    implicitHeight: 14
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: 3
                        radius: 9
                        color: Theme.tint(0.14)
                        // White in classic, accent in light, sunset gradient in dusk.
                        Rectangle {
                            width: parent.width * proSeekArea.frac
                            height: parent.height
                            radius: 9
                            color: Theme.seekFill
                            visible: !Theme.accentGradient
                        }
                        VAccentFill {
                            width: parent.width * proSeekArea.frac
                            height: parent.height
                            radius: 9
                            farEnd: true
                            span: parent.width
                            visible: Theme.accentGradient
                        }
                    }
                    // Press or drag anywhere on the rail: the picture follows the
                    // pointer (a seek every 120 ms) and lands on release.
                    property bool scrubbing: false
                    property real scrubFrac: 0
                    readonly property real frac: scrubbing ? scrubFrac : Math.max(0, Math.min(1, veyra.progress))
                    Rectangle {
                        width: 11; height: 11; radius: 5.5
                        color: Theme.seekThumb
                        border.width: Theme.light ? 1.5 : 0
                        border.color: Theme.seekThumbBorder
                        anchors.verticalCenter: parent.verticalCenter
                        x: proSeekArea.frac * proSeekArea.width - width / 2
                        visible: proSeekMouse.containsMouse || proSeekArea.scrubbing
                    }
                    Timer {
                        id: proScrubSeek
                        // Restarted on every move, so it fires only once the drag settles
                        // (see CineBar.qml for why overlapping seeks break playback).
                        interval: 250
                        onTriggered: if (proSeekArea.scrubbing) veyra.seekTo(veyra.timelineSeconds(proSeekArea.scrubFrac))
                    }
                    MouseArea {
                        id: proSeekMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: veyra.timelineSeekable
                        cursorShape: Qt.PointingHandCursor
                        preventStealing: true
                        function fracAt(x) { return Math.max(0, Math.min(1, x / Math.max(1, proSeekArea.width))) }
                        onPressed: mouse => { proSeekArea.scrubFrac = fracAt(mouse.x); proSeekArea.scrubbing = true }
                        onPositionChanged: mouse => {
                            if (!proSeekArea.scrubbing) return
                            proSeekArea.scrubFrac = fracAt(mouse.x)
                            proScrubSeek.restart()
                        }
                        onReleased: mouse => {
                            proScrubSeek.stop()
                            const target = veyra.timelineSeconds(fracAt(mouse.x))
                            proSeekArea.scrubbing = false
                            veyra.seekTo(target)
                        }
                        onCanceled: { proScrubSeek.stop(); proSeekArea.scrubbing = false }
                    }
                }
                Text {
                    text: veyra.durationText
                    visible: !veyra.liveTimeshift.available
                    color: Theme.t2
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.fsSmall
                }
                VButton {
                    objectName: "pro-return-live"
                    visible: veyra.liveTimeshift.available
                    ghost: true
                    text: qsTr("回到直播")
                    onClicked: veyra.returnToLive()
                }
            }
            RowLayout {
                id: playbackActions
                objectName: "pro-transport-actions"
                anchors.right: parent.right
                y: transport.compact ? 34 : 0
                height: 34
                spacing: 10
                PlaybackRateButton { objectName: "pro-playback-rate" }
                RotateButton { objectName: "pro-rotate" }
                VTag {
                    objectName: "pro-fg-tag"
                    visible: veyra.hasSource
                    kind: veyra.fgEnabled ? "acc" : ""
                    text: veyra.fgEnabled ? veyra.fgMultiplier + "X" : qsTr("补帧关")
                }
                // Subtitle and audio-track menus (field request 2026-10-01), the same menus as the
                // 极简 pill's, beside the fullscreen button.
                component BarButton: Item {
                    id: barBtn
                    property string glyph: ""
                    property string tip: ""
                    property bool highlighted: false
                    signal tapped()
                    implicitWidth: 28; implicitHeight: 28
                    VIcon {
                        anchors.centerIn: parent
                        name: barBtn.glyph
                        color: barBtn.highlighted ? Theme.warn : barHover.hovered ? Theme.t1 : Theme.t2
                    }
                    HoverHandler { id: barHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: barBtn.tapped() }
                    ToolTip.visible: barHover.hovered
                    ToolTip.text: barBtn.tip
                }
                VButton {
                    id: proOnlineQualityButton
                    objectName: "pro-online-quality"
                    readonly property var onlineState: veyra.onlineStreamState || ({})
                    visible: !!(onlineState.active && onlineState.qualities && onlineState.qualities.length > 0)
                    ghost: true
                    text: onlineState.qualityBadge || onlineState.qualityLabel || qsTr("清晰度")
                    trailingIcon: "down"
                    tip: qsTr("切换在线清晰度 / HDR")
                    onClicked: proOnlineQualityMenu.openAt(proOnlineQualityButton, "up")
                }
                BarButton {
                    id: proDanmakuButton
                    objectName: "pro-danmaku-toggle"
                    readonly property var onlineState: veyra.onlineStreamState || ({})
                    visible: !!(onlineState.active && onlineState.hasDanmaku)
                    glyph: "type"
                    highlighted: veyra.danmakuEnabled === true
                    tip: veyra.danmakuEnabled === true ? qsTr("弹幕 / 实时聊天：开（点击关闭）") : qsTr("弹幕 / 实时聊天：关（点击开启）")
                    onTapped: veyra.danmakuEnabled = !veyra.danmakuEnabled
                }
                BarButton {
                    id: proCcButton
                    objectName: "pro-subtitles"
                    glyph: "cc"
                    tip: qsTr("字幕与实时翻译")
                    visible: veyra.hasSource
                    onTapped: proCcMenu.openAt(proCcButton, "up")
                }
                BarButton {
                    id: proAudioButton
                    objectName: "pro-audio-tracks"
                    glyph: proAudioMenu.captureSource ? "vol" : "music"
                    tip: proAudioMenu.buttonLabel
                    highlighted: proAudioMenu.monitorOff
                    visible: veyra.hasSource && (!veyra.isCapture || proAudioMenu.captureSource)
                    onTapped: proAudioMenu.openAt(proAudioButton, "up")
                }
                BarButton {
                    id: proPlaylistButton
                    objectName: "pro-playlist"
                    glyph: "list"
                    tip: qsTr("播放列表")
                    enabled: root.playlistActionEnabled
                    Accessible.role: Accessible.Button
                    Accessible.name: tip
                    Accessible.onPressAction: if (enabled) proPlaylistButton.tapped()
                    onTapped: veyra.showPlaylist()
                }
                // Fullscreen, at the picture's bottom-right corner where players put it.
                Item {
                    objectName: "pro-fullscreen"
                    implicitWidth: 28; implicitHeight: 28
                    VIcon { anchors.centerIn: parent; name: "max"; color: fullHover.hovered ? Theme.t1 : Theme.t2 }
                    HoverHandler { id: fullHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.requestFullscreen() }
                    ToolTip.visible: fullHover.hovered
                    ToolTip.text: qsTr("全屏（双击画面 / F11）· 全屏后按 %1 打开快速调节").arg("Home")
                }
            }
        }
    }

    // --- meters (at least 176px, three cards; collapsible to a 54px bar) --
    RowLayout {
        id: meters
        objectName: "pro-meters-expanded"
        visible: !root.overlay && root.showMeters && !root.metersCollapsed
        anchors.left: vwrap.left
        anchors.top: vwrap.bottom
        anchors.topMargin: root.metersGap
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        width: vwrap.width
        spacing: 10

        // Card 1: signal chain. Reported values only.
        // A narrow picture column (wide inspector, small window) drops this card
        // first, so the stage timings beside it keep room to read.
        Rectangle {
            id: meter1
            objectName: "pro-signal-card"
            readonly property var inputInfo: veyra.inputSignal || ({})
            visible: meters.width >= 850
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 246
            // Use pixel widths in the same range as the minimum. A ratio
            // below the minimum is clamped and would squeeze the other cards.
            Layout.preferredWidth: 270
            radius: Theme.rCard
            color: Theme.card
            border.width: 1
            border.color: Theme.stroke
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 8
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 3
                RowLayout {
                    Layout.fillWidth: true
                    VEyebrow { Layout.fillWidth: true; text: qsTr("信号") }
                    Text {
                        objectName: "pro-total-rate"
                        text: qsTr("总码率") + "  " + (meter1.inputInfo.totalRate || "—")
                        color: Theme.t2; font.family: Theme.fontUi; font.pixelSize: 12
                    }
                    // 刷新显示器状态: Windows HDR, refresh rate and variable refresh are
                    // read on events only (startup, a display or monitor change, the
                    // 可变刷新 switch turned on); this asks the driver again.
                    Item {
                        implicitWidth: 22; implicitHeight: 22
                        VButton {
                            objectName: "pro-display-refresh"
                            anchors.fill: parent
                            visible: !veyra.displayChecking
                            icon: true; ghost: true; iconName: "refresh"; tip: qsTr("刷新显示器状态")
                            onClicked: veyra.recheckDisplay()
                        }
                        VSpinner { anchors.centerIn: parent; visible: veyra.displayChecking }
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 8
                    rowSpacing: 2
                    RowLayout {
                        Layout.columnSpan: 2
                        Layout.fillWidth: true
                        Text { text: qsTr("输入"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                        Text {
                            objectName: "pro-input-format"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: {
                                if (!veyra.sourceSummary) return "—"
                                const parts = []
                                if (meter1.inputInfo.videoCodec) parts.push(meter1.inputInfo.videoCodec)
                                parts.push(veyra.sourceSummary.replace("x", "×"))
                                if (veyra.sourceFps > 0) parts.push(veyra.sourceFps.toFixed(2) + (meter1.inputInfo.deinterlaced ? "i" : ""))
                                return parts.join(" · ")
                            }
                            color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                            horizontalAlignment: Text.AlignRight
                            fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight
                        }
                    }
                    Text { text: qsTr("视频"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                    Text {
                        objectName: "pro-video-rate"
                        Layout.fillWidth: true
                        text: meter1.inputInfo.videoRate || "—"
                        color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                        horizontalAlignment: Text.AlignRight
                    }
                    Text { text: qsTr("音频"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                    Text {
                        objectName: "pro-audio-format"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: [meter1.inputInfo.audioFormat, meter1.inputInfo.audioRate].filter(Boolean).join(" · ") || "—"
                        color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                        horizontalAlignment: Text.AlignRight
                        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight
                    }
                    Text { text: qsTr("预览"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                    Text {
                        objectName: "pro-preview-size"
                        Layout.fillWidth: true
                        text: veyra.previewSummary ? veyra.previewSummary.replace("x", "×") : "—"
                        color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                        horizontalAlignment: Text.AlignRight
                    }
                    Text { text: qsTr("色彩"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                    Text {
                        Layout.fillWidth: true
                        text: veyra.colorStatus.length > 0 ? veyra.colorStatus : "—"
                        color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                    }
                    // The shown monitor: the video's while playing, otherwise the window's.
                    Text { text: qsTr("系统 HDR"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                    Text {
                        objectName: "pro-display-hdr"
                        Layout.fillWidth: true
                        text: veyra.displayHdr > 0 ? qsTr("开") : veyra.displayHdr === 0 ? qsTr("关") : qsTr("未知")
                        color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                        horizontalAlignment: Text.AlignRight
                    }
                    Text { text: qsTr("可变刷新"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                    Text {
                        objectName: "pro-display-vrr"
                        Layout.fillWidth: true
                        text: veyra.vrrSummary + (veyra.displayRefreshHz > 0 ? " · " + veyra.displayRefreshHz.toFixed(0) + " Hz" : "")
                        color: veyra.vrrState >= 4 ? Theme.ok : Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                    }
                    // Network / server playback (#48): buffer, download speed, reconnects.
                    Text { visible: veyra.networkActive; text: qsTr("网络"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                    Text {
                        objectName: "pro-network-summary"
                        visible: veyra.networkActive
                        Layout.fillWidth: true
                        text: veyra.networkSummary
                        color: veyra.networkHolding ? Theme.warn : Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                        horizontalAlignment: Text.AlignRight
                        // The card is narrow: the three figures wrap instead of losing the last one.
                        wrapMode: Text.WordWrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                }
                Item { Layout.fillHeight: true }
            }
        }

        // Card 2: per-stage GPU cost. Only stages the engine actually timed are
        // listed; a stage with no measurement is drawn as unmeasured.
        Rectangle {
            id: meter2
            objectName: "pro-meter-stages"
            readonly property var stageRows: veyra.stageTimings
            // Too narrow for label, bar and value side by side in two columns: the
            // bars and the budget note go, the values stay.
            readonly property bool narrow: width < 380
            clip: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 300
            radius: Theme.rCard
            color: Theme.card
            border.width: 1
            border.color: Theme.stroke
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 5
                RowLayout {
                    Layout.fillWidth: true
                    VEyebrow { text: qsTr("GPU 阶段耗时 · 最近一秒平均"); Layout.fillWidth: true }
                    Text {
                        visible: !meter2.narrow
                        text: qsTr("预算 ") + veyra.stageBudgetMs.toFixed(1) + qsTr(" ms / 源帧")
                        color: Theme.t3
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                }
                // Compact 1-line signal fallback when narrow window hides the left Signal card.
                RowLayout {
                    visible: !meter1.visible
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        color: Theme.t3
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                        text: (veyra.sourceSummary.length > 0 ? veyra.sourceSummary + " · " + veyra.sourceFps.toFixed(0) + "p" : "—")
                              + (veyra.colorStatus.length > 0 ? " · " + veyra.colorStatus : "")
                              + (veyra.displayRefreshHz > 0 ? " · " + Math.round(veyra.displayRefreshHz) + "Hz" : "")
                    }
                }
                // Switch to one column when two complete translated readings do not fit.
                GridLayout {
                    id: stageGrid
                    objectName: "pro-stage-grid"
                    // The label column fits the longest stage name in the interface
                    // language (52px held two Chinese characters; translations run longer).
                    FontMetrics { id: stageLabelMetrics; font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall }
                    readonly property real stageLabelWidth: {
                        let w = 52
                        for (const r of meter2.stageRows) w = Math.max(w, Math.ceil(stageLabelMetrics.advanceWidth(r.label || "")) + 6)
                        return w
                    }
                    // The value column fits "000.0 ms" and the unmeasured word in the interface
                    // language (a fixed 48px let the English "Not measured" run out of the card).
                    FontMetrics { id: stageValueMetrics; font.family: Theme.fontMono; font.pixelSize: 11 }
                    readonly property real stageValueWidth: Math.min(120, Math.ceil(Math.max(stageValueMetrics.advanceWidth("000.0 ms"), stageValueMetrics.advanceWidth(qsTr("未测量")))) + 2)
                    Layout.fillWidth: true
                    property int lastVisibleColumns: 2
                    columns: (meter2.visible && meter2.width > 0)
                        ? (meter2.width - 28 >= 2 * (stageLabelWidth + stageValueWidth + 16) + 16 ? 2 : 1)
                        : lastVisibleColumns
                    onColumnsChanged: if (meter2.visible && meter2.width > 0) lastVisibleColumns = columns
                    columnSpacing: 16
                    rowSpacing: 6
                    flow: GridLayout.TopToBottom
                    rows: Math.max(1, Math.ceil(meter2.stageRows.length / columns))
                // The model is the row count, not the list: the list is a new array on
                // every snapshot, and a list model rebuilt the rows each time, so every
                // bar restarted from 0 (the 0 / 5.8 / 0 / 5.8 flicker in the field).
                Repeater {
                    model: meter2.stageRows.length
                    delegate: RowLayout {
                        id: stageRow
                        required property int index
                        readonly property var modelData: meter2.stageRows[index] || ({ label: "", ms: 0, fraction: 0, measured: false, color: "transparent" })
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        spacing: 8
                        Text {
                            Layout.preferredWidth: stageGrid.stageLabelWidth
                            Layout.minimumWidth: Math.min(stageGrid.stageLabelWidth, Math.max(0, stageRow.width - stageGrid.stageValueWidth - 16))
                            text: modelData.label
                            color: Theme.t2
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsSmall
                            elide: Text.ElideRight
                        }
                        Item {
                            Layout.fillWidth: true
                            visible: !meter2.narrow
                            implicitHeight: 5
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                height: 5
                                radius: 9
                                color: Theme.tint(0.09)
                                Rectangle {
                                    objectName: "stage-bar-fill"
                                    width: root.barsArmed ? Math.round(parent.width * (root.barsSettled ? liveFraction.value : Math.max(0, Math.min(1, modelData.fraction)))) : 0
                                    height: parent.height
                                    radius: 9
                                    color: modelData.color
                                    VTelemetryValue {
                                        id: liveFraction
                                        targetValue: Math.max(0, Math.min(1, modelData.fraction))
                                        animate: root.barsSettled && stageRow.visible && !Theme.reduced
                                        duration: 800
                                    }
                                    Behavior on width { enabled: stageRow.visible && !root.barsSettled; SequentialAnimation {
                                        PauseAnimation { duration: root.barsSettled ? 0 : Theme.d(120 + stageRow.index * 60) }
                                        NumberAnimation { duration: Theme.d(800); easing.bezierCurve: Theme.springSoft } } }
                                }
                            }
                        }
                        Text {
                            Layout.preferredWidth: stageRow.parent ? stageRow.parent.stageValueWidth : 48
                            Layout.minimumWidth: Math.min(stageGrid.stageValueWidth, stageRow.width * 0.54)
                            elide: Text.ElideRight
                            text: modelData.measured ? modelData.ms.toFixed(1) + " ms" : modelData.sdk ? qsTr("SDK 内部") : qsTr("未测量")
                            HoverHandler { id: stageValueHover }
                            ToolTip.visible: stageValueHover.hovered && (modelData.measured || modelData.sdk === true)
                            // Built only while hovered: modelData is a new map every snapshot.
                            ToolTip.text: !stageValueHover.hovered ? ""
                                : modelData.sdk && !modelData.measured
                                ? qsTr("XeSS 在 SDK 内部生成帧，Veyra 无法单独计时这一步")
                                : modelData.label + " · " + qsTr("平均 ") + modelData.ms.toFixed(2) + " ms · P95 " + (modelData.p95 || 0).toFixed(2) + qsTr(" ms（最近一秒）")
                            color: modelData.measured ? Theme.t1 : Theme.t3
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }
                }
                Item { Layout.fillHeight: true }
            }
        }

        // Card 3: frame rate and cadence.
        Rectangle {
            id: meter3
            readonly property bool wide: width >= 380
            clip: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 230
            radius: Theme.rCard
            color: Theme.card
            border.width: 1
            border.color: Theme.stroke
            ColumnLayout {
                id: meter3Content
                anchors.fill: parent
                anchors.margins: 12
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        spacing: 4
                        VEyebrow { text: qsTr("帧率与节奏") }

                        // Three compact columns: submit rate, true DXGI scanout rate, and
                        // true scanout 1% low (never mixed with submission intervals).
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 5
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 1
                                Text {
                                    objectName: "fps-submit"
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: veyra.submitFpsKnown ? veyra.submitFps.toFixed(1) : qsTr("未测")
                                    color: veyra.submitFpsKnown ? Theme.t1 : Theme.t3
                                    font.family: Theme.fontMono
                                    font.pixelSize: 15
                                    font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                                }
                                Text {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: veyra.submitFpsLabel
                                    color: Theme.t3
                                    font.family: Theme.fontUi
                                    font.pixelSize: 10
                                }
                            }
                            Rectangle { implicitWidth: 1; implicitHeight: 22; color: Theme.stroke2 }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 1
                                HoverHandler { id: scanoutFpsHover }
                                ToolTip.visible: scanoutFpsHover.hovered && veyra.scanoutFpsHint.length > 0
                                ToolTip.text: veyra.scanoutFpsHint
                                Text {
                                    objectName: "fps-scanout"
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: veyra.scanoutFpsKnown ? veyra.scanoutFps.toFixed(1) : "—"
                                    color: veyra.scanoutFpsKnown ? Theme.ok : Theme.t3
                                    font.family: Theme.fontMono
                                    font.pixelSize: 16
                                    font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                                }
                                Text {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: qsTr("上屏")
                                    color: Theme.t3
                                    font.family: Theme.fontUi
                                    font.pixelSize: 10
                                }
                            }
                            Rectangle { implicitWidth: 1; implicitHeight: 22; color: Theme.stroke2 }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 1
                                HoverHandler { id: lowFpsHover }
                                ToolTip.visible: lowFpsHover.hovered && veyra.scanoutLowFpsHint.length > 0
                                ToolTip.text: veyra.scanoutLowFpsHint
                                Text {
                                    objectName: "fps-low1"
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: veyra.scanoutLowFpsKnown ? veyra.scanoutLowFps.toFixed(1) : "—"
                                    color: veyra.scanoutLowFpsKnown ? Theme.t1 : Theme.t3
                                    font.family: Theme.fontMono
                                    font.pixelSize: 15
                                    font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                                }
                                Text {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: qsTr("1% low")
                                    color: Theme.t3
                                    font.family: Theme.fontUi
                                    font.pixelSize: 10
                                }
                            }
                        }
                        // Frame-time line (design .spark): submit interval over the last
                        // 12 s, the dashed line is the source frame budget.
                        Canvas {
                            id: spark
                            objectName: "fps-sparkline"
                            visible: meter3.wide
                            Layout.fillWidth: true
                            Layout.preferredHeight: 24
                            readonly property var points: veyra.frameTimes
                            onPointsChanged: requestPaint()
                            onWidthChanged: requestPaint()
                            Connections { target: Theme; function onPaletteNameChanged() { spark.requestPaint() } }
                            onPaint: {
                                const g = getContext("2d"); g.reset()
                                const pts = points || []
                                const budget = veyra.stageBudgetMs
                                if (pts.length < 2) return
                                let lo = budget > 0 ? budget : pts[0], hi = lo
                                for (const v of pts) { lo = Math.min(lo, v); hi = Math.max(hi, v) }
                                const pad = Math.max(0.5, (hi - lo) * 0.2); lo -= pad; hi += pad
                                const y = v => height - 2 - (v - lo) / (hi - lo) * (height - 4)
                                if (budget > 0) {
                                    g.strokeStyle = Theme.tint(0.14); g.lineWidth = 1; g.setLineDash([3, 3])
                                    g.beginPath(); g.moveTo(0, y(budget)); g.lineTo(width, y(budget)); g.stroke(); g.setLineDash([])
                                }
                                const x = i => i / 47 * width + (48 - pts.length) / 47 * width
                                const grad = g.createLinearGradient(0, 0, 0, height)
                                grad.addColorStop(0, Qt.rgba(61 / 255, 220 / 255, 132 / 255, 0.25)); grad.addColorStop(1, Qt.rgba(61 / 255, 220 / 255, 132 / 255, 0))
                                g.beginPath(); pts.forEach((v, i) => i ? g.lineTo(x(i), y(v)) : g.moveTo(x(i), y(v)))
                                g.lineTo(x(pts.length - 1), height); g.lineTo(x(0), height); g.closePath(); g.fillStyle = grad; g.fill()
                                g.beginPath(); pts.forEach((v, i) => i ? g.lineTo(x(i), y(v)) : g.moveTo(x(i), y(v)))
                                g.strokeStyle = Theme.ok; g.lineWidth = 1.5; g.stroke()
                            }
                        }
                        GridLayout {
                            visible: meter3.wide
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 14
                            rowSpacing: 3
                            Text { text: qsTr("进程内待呈现"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                            Text {
                                Layout.fillWidth: true
                                text: veyra.queuedFramesKnown ? veyra.queuedFrames.toFixed(0) + qsTr(" 帧") : qsTr("未测")
                                color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                                horizontalAlignment: Text.AlignRight
                            }
                            Text { text: qsTr("跳过源帧"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 12 }
                            Text {
                                Layout.fillWidth: true
                                text: String(veyra.skippedFrames)
                                color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: 12
                                horizontalAlignment: Text.AlignRight
                            }
                        }
                        PerfOrbs { visible: !meter3.wide; size: 44; spacing: 8; onDiagnosticsRequested: root.requestDiagnostics() }
                    }
                    PerfOrbs { visible: meter3.wide; size: 50; Layout.alignment: Qt.AlignVCenter; onDiagnosticsRequested: root.requestDiagnostics() }
                }
                StatusSummary { Layout.fillWidth: true }
            }
        }
    }

    // Collapsed single-row telemetry bar (54 px): frees ~125-145 px of vertical
    // viewport space while keeping FPS triad, signal/status, and all 3 PerfOrbs.
    Rectangle {
        id: metersCompactBar
        objectName: "pro-meters-compact"
        visible: !root.overlay && root.showMeters && root.metersCollapsed
        anchors.left: vwrap.left
        anchors.top: vwrap.bottom
        anchors.topMargin: root.metersGap
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        width: vwrap.width
        radius: Theme.rCard
        color: Theme.card
        border.width: 1
        border.color: Theme.stroke
        clip: true

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 12
            anchors.topMargin: 5
            anchors.bottomMargin: 5
            spacing: 10

            // 1. Core FPS triad: submit / true scanout / true 1% low avg.
            RowLayout {
                Layout.alignment: Qt.AlignVCenter
                spacing: 8
                ColumnLayout {
                    spacing: 0
                    Text {
                        objectName: "pro-compact-fps-submit"
                        text: veyra.submitFpsKnown ? veyra.submitFps.toFixed(1) : qsTr("未测")
                        color: veyra.submitFpsKnown ? Theme.t1 : Theme.t3
                        font.family: Theme.fontMono
                        font.pixelSize: 13
                        font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                    }
                    Text {
                        text: veyra.submitFpsLabel
                        color: Theme.t3
                        font.family: Theme.fontUi
                        font.pixelSize: 9
                    }
                }
                Rectangle { implicitWidth: 1; implicitHeight: 22; color: Theme.stroke2 }
                ColumnLayout {
                    spacing: 0
                    HoverHandler { id: compactScanoutHover }
                    ToolTip.visible: compactScanoutHover.hovered && veyra.scanoutFpsHint.length > 0
                    ToolTip.text: veyra.scanoutFpsHint
                    Text {
                        objectName: "pro-compact-fps-scanout"
                        text: veyra.scanoutFpsKnown ? veyra.scanoutFps.toFixed(1) : "—"
                        color: veyra.scanoutFpsKnown ? Theme.ok : Theme.t3
                        font.family: Theme.fontMono
                        font.pixelSize: 14
                        font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                    }
                    Text {
                        text: qsTr("上屏")
                        color: Theme.t3
                        font.family: Theme.fontUi
                        font.pixelSize: 9
                    }
                }
                Rectangle { implicitWidth: 1; implicitHeight: 22; color: Theme.stroke2 }
                ColumnLayout {
                    spacing: 0
                    HoverHandler { id: compactLowHover }
                    ToolTip.visible: compactLowHover.hovered && veyra.scanoutLowFpsHint.length > 0
                    ToolTip.text: veyra.scanoutLowFpsHint
                    Text {
                        objectName: "pro-compact-fps-low1"
                        text: veyra.scanoutLowFpsKnown ? veyra.scanoutLowFps.toFixed(1) : "—"
                        color: veyra.scanoutLowFpsKnown ? Theme.t1 : Theme.t3
                        font.family: Theme.fontMono
                        font.pixelSize: 13
                        font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                    }
                    Text {
                        text: qsTr("1% low")
                        color: Theme.t3
                        font.family: Theme.fontUi
                        font.pixelSize: 9
                    }
                }
            }

            Rectangle { implicitWidth: 1; implicitHeight: 28; color: Theme.stroke2 }

            // 2. Signal summary + live status light.
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.alignment: Qt.AlignVCenter
                spacing: 2
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        objectName: "pro-compact-signal"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        elide: Text.ElideRight
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                        color: Theme.t2
                        text: {
                            let parts = []
                            if (veyra.sourceSummary.length > 0)
                                parts.push(veyra.sourceSummary + " · " + veyra.sourceFps.toFixed(2))
                            if (veyra.outputSummary.length > 0 && veyra.outputSummary !== veyra.sourceSummary)
                                parts.push("→ " + veyra.outputSummary)
                            if (veyra.colorStatus.length > 0)
                                parts.push(veyra.colorStatus)
                            if (veyra.displayRefreshHz > 0)
                                parts.push((veyra.vrrState >= 4 ? "VRR " : "") + veyra.displayRefreshHz.toFixed(0) + " Hz")
                            return parts.length > 0 ? parts.join(" · ") : "—"
                        }
                    }
                    Item {
                        visible: metersCompactBar.width >= 600
                        implicitWidth: 18; implicitHeight: 18
                        VButton {
                            objectName: "pro-compact-display-refresh"
                            anchors.fill: parent
                            visible: !veyra.displayChecking
                            icon: true; ghost: true; iconName: "refresh"; tip: qsTr("刷新显示器状态")
                            onClicked: veyra.recheckDisplay()
                        }
                        VSpinner { anchors.centerIn: parent; visible: veyra.displayChecking }
                    }
                }
                ProStatusLight {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    maximumLines: 1
                }
            }

            Rectangle {
                visible: metersCompactBar.width >= 520
                implicitWidth: 1; implicitHeight: 28; color: Theme.stroke2
            }

            // 3. All three live performance orbs preserved on the right.
            PerfOrbs {
                objectName: "pro-compact-perf-orbs"
                visible: metersCompactBar.width >= 520
                size: 36
                showLabels: false
                spacing: 8
                Layout.alignment: Qt.AlignVCenter
                onDiagnosticsRequested: root.requestDiagnostics()
            }
        }
    }

    // Center pull-tab straddling the top edge of the bottom telemetry panel
    // (2 px clear below vwrap, never overlapping videoArea / native HWND).
    Rectangle {
        id: metersToggleTab
        objectName: "pro-meters-toggle"
        visible: !root.overlay && root.showMeters && !root.onboardingActive
        z: 6
        anchors.horizontalCenter: vwrap.horizontalCenter
        anchors.top: vwrap.bottom
        anchors.topMargin: 2
        width: 54
        height: 15
        radius: 7.5
        color: metersToggleHover.hovered ? Theme.card3 : Theme.card2
        border.width: 1
        border.color: metersToggleHover.hovered ? Theme.accent : Theme.stroke2
        Behavior on color { ColorAnimation { duration: Theme.d(Theme.durFast) } }
        Behavior on border.color { ColorAnimation { duration: Theme.d(Theme.durFast) } }

        VIcon {
            anchors.centerIn: parent
            name: "down"
            size: 11
            color: metersToggleHover.hovered ? Theme.t1 : Theme.t2
            rotation: root.metersCollapsed ? 180 : 0
            Behavior on rotation { NumberAnimation { duration: Theme.d(180); easing.type: Easing.OutCubic } }
        }
        HoverHandler { id: metersToggleHover; cursorShape: Qt.PointingHandCursor }
        TapHandler {
            onTapped: veyra.setPreference("proMetersCollapsed", !root.metersCollapsed)
        }
        ToolTip.visible: metersToggleHover.hovered
        ToolTip.delay: 300
        ToolTip.text: root.metersCollapsed ? qsTr("展开监控面板") : qsTr("收起监控面板")
        Accessible.role: Accessible.Button
        Accessible.name: root.metersCollapsed ? qsTr("展开监控面板") : qsTr("收起监控面板")
        Accessible.onPressAction: veyra.setPreference("proMetersCollapsed", !root.metersCollapsed)
    }

    // --- inspector (376px by default, rows 2-3) ----------------------------
    // The panel can be widened by dragging the gap between it and the picture
    // (field request 2026-10-05); the width is remembered, a double click on the
    // gap returns to the design's 376px. It never goes narrower than that, and
    // the picture keeps at least 640px, where the meters under it still read.
    readonly property real inspectorMax: Math.max(376, root.width - 14 * 2 - 10 - 640)
    property real inspectorDrag: -1
    readonly property real inspectorWidth: Math.max(376, Math.min(inspectorMax,
        inspectorDrag >= 0 ? inspectorDrag : Number(veyra.preferences.listInspectorWidth || 376)))
    MouseArea {
        id: inspectorSplit
        objectName: "pro-inspector-split"
        visible: !root.overlay
        x: insp.x - 10
        y: insp.y
        width: 10
        height: insp.height
        cursorShape: Qt.SplitHCursor
        hoverEnabled: true
        preventStealing: true
        property real pressX: 0
        property real pressWidth: 0
        onPressed: mouse => {
            pressX = mapToItem(root, mouse.x, 0).x
            pressWidth = root.inspectorWidth
            root.inspectorDrag = pressWidth
        }
        onPositionChanged: mouse => {
            if (!pressed) return
            root.inspectorDrag = Math.max(376, Math.min(root.inspectorMax, pressWidth - (mapToItem(root, mouse.x, 0).x - pressX)))
        }
        onReleased: {
            const width = Math.round(root.inspectorWidth)
            root.inspectorDrag = -1
            veyra.setPreference("listInspectorWidth", width)
        }
        onCanceled: root.inspectorDrag = -1
        onDoubleClicked: veyra.setPreference("listInspectorWidth", 376)
        // A hairline handle while the pointer is on the gap.
        Rectangle {
            anchors.centerIn: parent
            width: 3
            height: 36
            radius: 1.5
            color: inspectorSplit.pressed ? Theme.accent : Theme.tint(0.28)
            opacity: inspectorSplit.containsMouse || inspectorSplit.pressed ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.d(150) } }
        }
        // Beside the pointer: the attached tip sat at the top of this full-height strip.
        ToolTip {
            visible: inspectorSplit.containsMouse && !inspectorSplit.pressed
            delay: 600
            x: -implicitWidth - 6
            y: inspectorSplit.mouseY + 16
            text: qsTr("拖动调整参数面板宽度 · 双击还原")
        }
    }
    Rectangle {
        id: insp
        objectName: "pro-inspector"
        readonly property bool videoCover: root.overlay
        property real coverRadius: radius
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.top: head.bottom
        anchors.topMargin: 10
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        width: root.overlay ? 376 : root.inspectorWidth
        radius: Theme.rCard
        color: Theme.card
        border.width: 1
        border.color: Theme.stroke
        clip: true
        // Quick-adjust: the same panel on the left edge of the fullscreen picture.
        states: State {
            name: "overlay"
            when: root.overlay
            AnchorChanges { target: insp; anchors.right: undefined; anchors.left: root.left; anchors.top: root.top }
            PropertyChanges { target: insp; anchors.leftMargin: 16; anchors.topMargin: 16; anchors.bottomMargin: 16 }
        }
        // A click on the panel's own background is not a click on the picture.
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: root.tab === "color" ? insp.border.width : 0
            anchors.rightMargin: root.tab === "color" ? insp.border.width : 0
            spacing: 0

            // .insp-tabs: five tabs, equal width, 30px, radius 9.
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 8
                spacing: 2
                Repeater {
                    model: [
                        { id: "quality", label: qsTr("画质") },
                        { id: "fg", label: qsTr("补帧") },
                        { id: "color", label: qsTr("色彩") },
                        { id: "audio", label: qsTr("声音") },
                        { id: "display", label: qsTr("显示") }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitWidth: tabLabel.implicitWidth + 10
                        implicitHeight: Math.max(30, tabLabel.implicitHeight + 8)
                        radius: 9
                        color: root.tab === modelData.id ? Theme.card3
                             : tabHover.hovered ? Theme.tint(0.05) : "transparent"
                        Behavior on color { ColorAnimation { duration: Theme.d(200) } }
                        Text {
                            id: tabLabel
                            width: Math.max(1, parent.width - 6)
                            anchors.centerIn: parent
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: modelData.label
                            color: root.tab === modelData.id ? Theme.t1 : Theme.t2
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsBody
                            font.weight: Font.Medium
                        }
                        HoverHandler { id: tabHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: root.tab = modelData.id }
                    }
                }
            }

            // .chainbar: the processing order, chips joined by arrows. Fixed order:
            // 补帧 is always last and RTX Video HDR sits immediately before it.
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 10
                Layout.rightMargin: 10
                implicitHeight: chainCol.implicitHeight + 20
                objectName: "pro-processing-order"
                // The design draws the chain bar on the 画质 tab only.
                // Leave the controls a usable scroll area in short windows.
                visible: root.tab === "quality" && insp.height >= 240
                radius: 12
                color: Theme.tint(0.03)
                border.width: 1
                border.color: Theme.stroke
                ColumnLayout {
                    id: chainCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 7
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        VEyebrow { text: qsTr("实时画质管线"); Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap }
                        Text {
                            readonly property bool hasBudget: veyra.chainTotalMsKnown === true && veyra.stageBudgetMs > 0
                            readonly property real headroom: hasBudget ? (veyra.stageBudgetMs - veyra.chainTotalMs) : 0
                            visible: hasBudget
                            text: headroom >= 0 ? qsTr("余量 %1 ms").arg(headroom.toFixed(1)) : qsTr("超预算 %1 ms").arg(Math.abs(headroom).toFixed(1))
                            color: headroom < 0 ? Theme.err : headroom < 2.0 ? Theme.warn : Theme.ok
                            font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Medium
                        }
                        Text { visible: !(veyra.chainTotalMsKnown === true && veyra.stageBudgetMs > 0); text: qsTr("点击定位"); color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11 }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 2
                        // .c.io: the chain starts at the input, which is not a node.
                        Rectangle {
                            width: inChip.implicitWidth + 18
                            height: 24
                            radius: 99
                            color: "transparent"
                            border.width: 1
                            border.color: Theme.stroke
                            Text {
                                id: inChip
                                anchors.centerIn: parent
                                text: veyra.sourceSummary && veyra.sourceSummary.length > 0 ? veyra.sourceSummary : qsTr("输入")
                                color: Theme.t3
                                font.family: Theme.fontUi
                                font.pixelSize: 11
                            }
                        }
                        Repeater {
                            model: root.processingOrder(veyra.chain, root.smartSrOrder)
                            delegate: Row {
                                required property var modelData
                                readonly property var nodeTiming: (veyra.nodeTimings || ({}))[String(modelData.id)] || ({})
                                readonly property string msBadge: nodeTiming.state === "measured" ? (" " + Number(nodeTiming.ms).toFixed(1) + "ms") : ""
                                spacing: 2
                                Text { text: "→"; color: Theme.t3; font.pixelSize: 10; anchors.verticalCenter: parent.verticalCenter }
                                Rectangle {
                                    width: chipLabel.implicitWidth + 18
                                    height: 24
                                    radius: 99
                                    color: Theme.card3
                                    border.width: 1
                                    border.color: nodeTiming.state === "failed" ? Theme.err : Theme.stroke
                                    opacity: modelData.enabled ? 1.0 : 0.4
                                    Text {
                                        id: chipLabel
                                        anchors.centerIn: parent
                                        text: modelData.label + parent.parent.msBadge
                                        color: Theme.t1
                                        font.family: Theme.fontUi
                                        font.pixelSize: 11
                                        font.strikeout: !modelData.enabled
                                    }
                                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                                    TapHandler { gesturePolicy: TapHandler.WithinBounds; onTapped: root.locateNode(modelData) }
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        visible: (veyra.flowBackend || "").length > 0
                        Text {
                            visible: (veyra.flowBackend || "").length > 0
                            text: qsTr("光流：") + (veyra.flowBackend || "")
                            color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
                            Layout.fillWidth: true; elide: Text.ElideRight
                        }
                    }
                }
            }

            // Body. Each tab shows the controls the engine actually has; where the
            // engine has no control yet, the panel says so instead of offering one
            // that would do nothing.
            Flickable {
                id: inspFlick
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.topMargin: 8
                contentHeight: body.implicitHeight
                clip: true
                ScrollBar.vertical: VScrollBar {
                    id: inspectorScroll
                    objectName: "pro-inspector-scrollbar"
                    wide: root.tab === "color" || root.tab === "quality"
                }

                ColumnLayout {
                    id: body
                    // CSS thin scrollbars consume 10px on the reference host;
                    // reserve their gutter instead of drawing over the colour card.
                    width: parent.width - 20 - ((root.tab === "quality" || (root.tab === "color" && inspectorScroll.size < 1)) ? inspectorScroll.implicitWidth : 0)
                    x: 10
                    spacing: 6

                    // --- 画质 -------------------------------------------------
                    ColumnLayout {
                        id: qualityCol
                        Layout.fillWidth: true
                        spacing: 6
                        visible: root.tab === "quality"

                        // The design builds the inspector from accordion cards, not
                        // flat rows: an icon, a title, a live summary line, a switch
                        // and a chevron, with nested groups inside.
                        VAccordion {
                            objectName: "list-video-denoise"
                            Layout.fillWidth: true
                            glyph: "sparkles"
                            hue: "#62CDB7"
                            title: qsTr("视频降噪")
                            summary: veyra.videoDenoiseEnabled ? qsTr("已开启") : qsTr("已关闭")
                            on: !!veyra.videoDenoiseEnabled
                            onToggled: checked => veyra.videoDenoiseEnabled = checked

                            VideoDenoiseEditor {
                                Layout.fillWidth: true
                                namePrefix: "list-denoise"
                                params: veyra.videoDenoiseParams || ({})
                                enabled: !!veyra.videoDenoiseEnabled
                                onEdited: (channel, amount) => veyra.setVideoDenoiseStrength(channel, amount)
                            }
                        }
                        // Spatial anti-aliasing (#53) runs at source size right after the
                        // input conversion, in front of SR, so jaggies are never enlarged.
                        VAccordion {
                            objectName: "list-anti-alias"
                            Layout.fillWidth: true
                            glyph: "type"
                            hue: "#7FD4FF"
                            title: qsTr("抗锯齿")
                            summary: veyra.antiAliasEnabled ? veyra.antiAliasParams.summary : qsTr("已关闭")
                            on: veyra.antiAliasEnabled
                            onToggled: on => veyra.antiAliasEnabled = on
                            AntiAliasEditor {
                                Layout.fillWidth: true
                                namePrefix: "list-aa"
                                params: veyra.antiAliasParams
                                onEdited: (key, amount) => veyra.setAntiAliasParameter(key, amount)
                            }
                        }

                        VAccordion {
                            id: srCard
                            objectName: "list-sr"
                            Layout.fillWidth: true
                            glyph: "sparkles"
                            hue: "#4F7BFF"
                            title: qsTr("AI 超分辨率")
                            switchAvailable: Support.available(veyra, "sr")
                            headerActions: VTag {
                                visible: veyra.running === true && veyra.applying !== true && veyra.srEnabled === true && veyra.srActive === false
                                text: veyra.srUnscaled4kNotice === true ? qsTr("当前源已是 4K，未放大") : qsTr("直通未生效")
                                kind: "warn"
                            }
                            summary: !switchAvailable ? Support.reason(veyra, "sr") : (veyra.srEnabled ? (veyra.srBackendChoices?.find(o => o.id === veyra.srAlgorithmOf(veyra.videoSrQuality))?.label || qsTr("RTX 视频超分")) : qsTr("已关闭"))
                                     + " · " + veyra.srTargetLabel
                                     + (supersampleShown ? "→" + (veyra.srOutput === 1 ? qsTr("片源尺寸") : ["", "", "2K", "4K", "5K", "6K", "7K"][veyra.srOutput]) : "")
                                     + (dualShown ? "→" + (veyra.srPrescale >= 150 ? (veyra.srPrescale - 100) + "%" : ["", "720p", "900p", "1080p", "1440p"][veyra.srPrescale]) + "→" + ["", "2K", "4K", "8K", "5K", "6K", "7K"][veyra.dualSrTargetIndex] : "")
                                     + (rtxVideoSr ? " · " + veyra.srQualityLabel(veyra.videoSrQuality, false) + (dualShown ? " / " + secondLabel : "")
                                        : dualShown ? " · " + qsTr("第二次 %1").arg(secondLabel) : "")
                            // Base target, then the supersample shrink (RTX Video SR), or the double SR
                            // reduction and second target while double SR is on (any algorithm), then the
                            // tier and the second algorithm. Each kept value is hidden while its mode is off.
                            readonly property bool rtxVideoSr: veyra.srAlgorithmOf(veyra.videoSrQuality).startsWith("rtx")
                            readonly property bool deblur: veyra.srAlgorithmOf(veyra.videoSrQuality) === "rtx-db"
                            readonly property bool supersampleShown: !deblur && !veyra.dualSrEnabled && veyra.srOutput > 0 && rtxVideoSr
                            readonly property bool dualShown: !deblur && veyra.dualSrEnabled && veyra.srPrescale > 0
                                && veyra.srAlgorithmOf(veyra.dualSrQuality) !== "rtx-db"
                            // "高码率 超高" for an RTX family, the algorithm name for DLSS SR / FSR.
                            readonly property string secondLabel: veyra.srQualityLabel(veyra.dualSrQuality, true)
                                || veyra.srBackendChoices?.find(o => o.id === veyra.srAlgorithmOf(veyra.dualSrQuality))?.label || ""
                            on: veyra.srEnabled
                            open: true
                            onToggled: on => veyra.srEnabled = on

                            VRow {
                                label: qsTr("超分算法")
                                VSelect {
                                    objectName: "list-sr-backend"
                                    implicitWidth: 210 // the RTX Video SR family names need more than the default 150
                                    options: veyra.srBackendChoices || []
                                    value: options.find(o => o.id === veyra.srAlgorithmOf(veyra.videoSrQuality))?.label || ""
                                    // Switching between RTX families keeps the tier.
                                    onPicked: id => veyra.videoSrQuality = veyra.srQualityFor(id, veyra.srTierOf(veyra.videoSrQuality))
                                }
                            }
                            VRow {
                                label: qsTr("DLSS 模型")
                                hint: qsTr("K 保留原有模型；M、L 为 DLSS 4.5。L 针对较低输入分辨率，实际画质与耗时取决于片源。")
                                // Also the model of a DLSS SR second pass under double SR.
                                visible: veyra.videoSrQuality === 0 || (srCard.dualShown && veyra.dualSrQuality === 0)
                                enabled: Support.available(veyra, "sr0")
                                VSelect {
                                    objectName: "list-dlss-sr-model"
                                    options: veyra.dlssSrModelChoices || []
                                    value: options.find(o => o.id === String(veyra.dlssSrModel))?.label || ""
                                    onPicked: id => veyra.dlssSrModel = Number(id)
                                }
                            }
                            SrStageEditor { Layout.fillWidth: true; namePrefix: "list" }


                        }

                        // RTX Video HDR: SDR -> HDR before frame generation. Runs
                        // only on an HDR display path; the status says why not.
                        VAccordion {
                            id: hdrCard
                            objectName: "list-video-hdr"
                            Layout.fillWidth: true
                            glyph: "sun"
                            hue: "#E58BD9"
                            title: "RTX Video HDR"
                            switchAvailable: Support.available(veyra, "video-hdr")
                            summary: !switchAvailable ? Support.reason(veyra, "video-hdr") : veyra.videoHdr ? (veyra.videoHdrStatus.length > 0 ? veyra.videoHdrStatus : qsTr("已开启")) : qsTr("已关闭")
                            on: veyra.videoHdr
                            onToggled: on => veyra.videoHdr = on
                            // RTX Video HDR is an SDR -> HDR stage: an HDR source
                            // keeps the native HDR path (and the HDR brightness
                            // management), so there is no "convert HDR sources" switch.
                            Repeater {
                                model: [{key:"contrast",label:qsTr("对比度"),from:0,to:200,def:125},
                                        {key:"saturation",label:qsTr("饱和度"),from:0,to:200,def:75},
                                        {key:"middleGray",label:qsTr("中灰"),from:10,to:100,def:44},
                                        {key:"peakNits",label:qsTr("峰值亮度 (nit)"),from:400,to:2000,def:1000}]
                                delegate: VRow {
                                    required property var modelData
                                    enabled: Support.available(veyra, "video-hdr")
                                    opacity: enabled ? 1 : 0.4
                                    label: modelData.label
                                    // modelData.scale turns an integer parameter into a
                                    // readable number (exposure is 1/100 EV); the unit
                                    // lives in the label, so every value stays short
                                    // enough for the rows to line up.
                                    value: modelData.scale
                                        ? (Number(veyra.videoHdrParams[modelData.key] ?? modelData.def) / modelData.scale).toFixed(2)
                                        : String(veyra.videoHdrParams[modelData.key] ?? "—")
                                    VSlider {
                                        objectName: "list-hdr-" + modelData.key
                                        implicitWidth: 120
                                        valueFromModel: true
                                        resettable: true; defaultValue: modelData.def
                                        from: modelData.from; to: modelData.to
                                        value: veyra.videoHdrParams[modelData.key] ?? modelData.def
                                        onMoved: value => veyra.setVideoHdrParameter(modelData.key, Math.round(value))
                                    }
                                }
                            }
                        }

                        // .stage: one NR card, its layers inside (pages-pro.js nrStage):
                        // "N 层依次处理 · 每层参数独立", a bar per layer lit when it
                        // runs, the add button at the bottom of the stage.
                        VAccordion {
                            id: nrStage
                            objectName: "list-nr-stage"
                            Layout.fillWidth: true
                            glyph: "wand"
                            hue: Theme.accent
                            title: qsTr("AI 画质增强（NR）")
                            summary: veyra.nrLayers.length > 0 ? veyra.nrLayers.length + qsTr(" 层依次处理 · 每层参数独立") : qsTr("未添加 NR 层")
                            // Master switch (field request 2026-10-02): every layer off
                            // at once; on again brings back the layers that were on.
                            enabledSwitch: veyra.nrLayers.length > 0
                            switchAvailable: Support.available(veyra, "nr")
                            switchObjectName: "list-nr-master"
                            on: veyra.nrAnyEnabled
                            bypassed: veyra.nrLayers.length > 0 && !veyra.nrAnyEnabled
                            onToggled: on => veyra.setAllNrEnabled(on)
                            open: true
                            headerActions: [
                                VTag {
                                    visible: veyra.running === true && veyra.applying !== true && veyra.nrAnyEnabled === true && veyra.nrActive === false
                                    text: qsTr("未生效")
                                    kind: "warn"
                                },
                                VTag { text: qsTr("实验"); kind: "exp" },
                                Row {
                                    objectName: "list-nr-count"
                                    spacing: 3
                                    Repeater {
                                        model: veyra.nrLayers
                                        delegate: Rectangle {
                                            required property var modelData
                                            width: 14; height: 4; radius: 3
                                            color: modelData.enabled ? Theme.accent : Theme.tint(0.18)
                                            Behavior on color { ColorAnimation { duration: Theme.d(200) } }
                                        }
                                    }
                                }
                            ]
                            // AMD NR's first start on an RX 7000 translates every GPU
                            // kernel (minutes on a GPU the shipped cache does not cover).
                            // After a few seconds of waiting, say so, count the wait and
                            // offer to go on without NR; a warm start never shows it.
                            Rectangle {
                                id: nrWarmup
                                objectName: "list-nr-warmup"
                                readonly property bool amdNrOn: veyra.nrLayers.some(l => l.enabled && l.runtime === 4)
                                readonly property bool active: amdNrOn && (veyra.nrPreparing === true || veyra.captureEnhancementLoading === true)
                                property int seconds: 0
                                onActiveChanged: seconds = 0
                                Timer { interval: 1000; repeat: true; running: nrWarmup.active; onTriggered: nrWarmup.seconds++ }
                                visible: active && seconds >= 3
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                implicitHeight: warmupCol.implicitHeight + 20
                                radius: 10
                                color: Theme.accentSoft
                                border.width: 1
                                border.color: Theme.accentGlow
                                ColumnLayout {
                                    id: warmupCol
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 10
                                    spacing: 6
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8
                                        VSpinner {}
                                        Text {
                                            Layout.fillWidth: true
                                            text: qsTr("正在准备 AMD NR · 已等待 %1").arg(veyra.formatTime(nrWarmup.seconds))
                                            color: Theme.t1
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.fsSmall
                                            font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                                            elide: Text.ElideRight
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: qsTr("首次使用可能要为这张显卡编译 GPU 内核，需要几分钟；完成后自动应用，之后启动约 1 秒。期间显示未应用 NR 的画面。")
                                        color: Theme.t2
                                        font.family: Theme.fontUi
                                        font.pixelSize: Theme.fsSmall
                                        wrapMode: Text.WordWrap
                                    }
                                    VButton {
                                        objectName: "list-nr-warmup-off"
                                        text: qsTr("暂不使用 NR")
                                        ghost: true
                                        onClicked: veyra.setAllNrEnabled(false)
                                    }
                                }
                            }
                            Repeater {
                                // Numeric count preserves delegates during slider edits.
                                model: veyra.nrLayers.length
                                delegate: NrLayerCard {
                                    id: layerCard
                                    required property int index
                                    Layout.topMargin: 4
                                    layerData: veyra.nrLayers[index]
                                    layerNumber: index + 1
                                    layerCount: veyra.nrLayers.length
                                    nrFirst: veyra.lowLatency
                                    onEdited: (nodeIndex,key,amount) => veyra.setNrLayerParameter(nodeIndex,key,amount)
                                    onEnabledEdited: (nodeIndex,enabled) => veyra.setEffectEnabled(nodeIndex,enabled)
                                    onDuplicateRequested: nodeIndex => { root.markPop(layerNumber + 1); root.selectedEffect = veyra.duplicateNrLayer(nodeIndex) }
                                    onRemoveRequested: nodeIndex => {
                                        if (layerCard.layerData.stackRequired) veyra.removeEffect(nodeIndex)
                                        else root.confirmRemoveLayer(layerCard,
                                            () => layerCard.bye(() => veyra.removeEffect(nodeIndex)))
                                    }
                                    onResetRequested: nodeIndex => destroyConfirm.askReset(layerCard.title, () => veyra.resetNrLayer(nodeIndex))
                                    onOrderEdited: enabled => veyra.lowLatency = enabled
                                }
                            }

                            // .addlayer: dashed, inside the stage; list mode adds and
                            // toggles layers, never reorders them.
                            AddLayerButton {
                                objectName: "list-nr-add"
                                full: veyra.nrLayers.length >= 4
                                label: qsTr("+  添加 NR 层")
                                note: full ? qsTr("（最多 4 层）") : qsTr("（加在 NR ") + veyra.nrLayers.length + qsTr(" 之后 · 最多 4 层）")
                                onAdd: { root.markPop(veyra.nrLayers.length + 1); root.selectedEffect = veyra.addEffect("nr") }
                            }
                            AddLayerButton {
                                objectName: "list-nr-stack-add"
                                readonly property bool hasBase: veyra.nrLayers.some(layer => layer.enabled && !layer.residualStack)
                                full: veyra.nrLayers.length >= 4 || !hasBase
                                label: qsTr("+  添加 NR 残差层")
                                note: veyra.nrLayers.length >= 4 ? qsTr("（最多 4 层）")
                                      : !hasBase ? "（" + qsTr("请先启用上方的原 NR 层") + "）"
                                      : qsTr("（加在 NR ") + veyra.nrLayers.length + qsTr(" 之后 · 最多 4 层）")
                                onAdd: { root.markPop(veyra.nrLayers.length + 1); root.selectedEffect = veyra.addEffect("nr", true) }
                            }

                            // Global NR options sit inside the NR stage, beside its layers
                            // (field request 2026-11-07): each runs once over the whole stack.
                            // Stage-5 output stabiliser. Global, not per-layer: it
                            // runs once after the whole NR stack. Default off, and
                            // off means the pass is never even dispatched.
                            VAccordion {
                                objectName: "list-output-stabiliser"
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                visible: veyra.nodeMode === 0
                                title: qsTr("输出稳定器 · 抗闪烁")
                                glyph: "shield"; hue: Theme.accent
                                summary: veyra.nrHoldStrength > 0
                                         ? qsTr("已开启 · 强度 ") + Math.round(veyra.nrHoldStrength * 100) + "%"
                                         : qsTr("默认关闭 · 只稳住没变化的画面，动的地方不拖影")
                                on: veyra.nrHoldStrength > 0
                                onToggled: on => veyra.nrHoldStrength = on ? 0.8 : 0
                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("比较源画面与上一帧：没有明显变化的像素沿用上一帧输出，明显变化的位置直接用新结果。") +
                                          qsTr("不重投影、不用光流，所以运动区域不会拖影。放在最后一层 NR 之后、超分与补帧之前。")
                                    wrapMode: Text.WordWrap
                                    color: Theme.t3
                                    font.family: Theme.fontUi; font.pixelSize: 11
                                }
                                VRow {
                                    label: qsTr("稳定强度")
                                    hint: qsTr("越高越稳，过高会显得发闷")
                                    visible: veyra.nrHoldStrength > 0
                                    value: Math.round(veyra.nrHoldStrength * 100) + "%"
                                    VSlider {
                                        objectName: "list-hold-strength"
                                        valueFromModel: true // the model keeps its binding after user input
                                        implicitWidth: 110
                                        from: 0.1; to: 1.0; inputScale: 100
                                        value: veyra.nrHoldStrength
                                        onMoved: value => veyra.nrHoldStrength = value
                                    }
                                }
                                VRow {
                                    label: qsTr("变化容差")
                                    hint: qsTr("越小越敏感，越大稳得越多")
                                    visible: veyra.nrHoldStrength > 0
                                    value: Number(veyra.nrHoldTolerance).toFixed(3)
                                    VSlider {
                                        objectName: "list-hold-tolerance"
                                        valueFromModel: true // the model keeps its binding after user input
                                        implicitWidth: 110
                                        inputDecimals: 3
                                        from: 0.005; to: 0.10
                                        value: veyra.nrHoldTolerance
                                        onMoved: value => veyra.nrHoldTolerance = value
                                    }
                                }
                            }

                            // NR inference reuse (src/pipeline/NrReuse.h). Global like the
                            // stabiliser and realtime preview only; default off, and off
                            // builds no reuse pass at all.
                            VAccordion {
                                objectName: "list-nr-reuse"
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                visible: veyra.nodeMode === 0
                                title: qsTr("AI 增强省性能模式（隔帧复用）")
                                glyph: "zap"; hue: Theme.accent
                                summary: veyra.nrReuseMode === 0
                                         ? qsTr("默认关闭 · 画面变化小时借用上一帧结果，最高省 30–50% 耗时")
                                         : veyra.nrReuseStatus.length > 0 ? veyra.nrReuseStatus
                                         : veyra.nrReuseMode === 1 ? qsTr("已开启 · 自动")
                                         : qsTr("已开启 · 每 ") + veyra.nrReuseMode + qsTr(" 帧复用 1 帧")
                                on: veyra.nrReuseMode !== 0
                                onToggled: on => veyra.nrReuseMode = on ? 1 : 0
                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("画面变化不大时借用上一帧 AI 增强结果并按运动对齐叠加，大幅降低显卡压力。60fps 以上或 4K 掉帧时推荐开启；高速甩镜头若觉有残影可关闭。导出和暂停单帧始终逐帧完整处理。")
                                    wrapMode: Text.WordWrap
                                    color: Theme.t3
                                    font.family: Theme.fontUi; font.pixelSize: 11
                                }
                                VRow {
                                    label: qsTr("复用方式")
                                    hint: qsTr("自动：只在显卡跟不上时启用；手动：按固定比例省性能")
                                    visible: veyra.nrReuseMode !== 0
                                    VSelect {
                                        objectName: "list-nr-reuse-mode"
                                        implicitWidth: 210
                                        options: [
                                            { id: "1", label: qsTr("自动（推荐）") },
                                            { id: "2", label: qsTr("手动 1/2 · 每 2 帧复用 1 帧") },
                                            { id: "3", label: qsTr("手动 1/3 · 每 3 帧复用 1 帧") },
                                            { id: "4", label: qsTr("手动 1/4 · 每 4 帧复用 1 帧") }
                                        ]
                                        value: (options.find(o => o.id === String(veyra.nrReuseMode)) || options[0]).label
                                        onPicked: id => veyra.nrReuseMode = Number(id)
                                    }
                                }
                            }

                            VRow {
                                visible: veyra.nodeMode === 0 && veyra.opticalFlowChoice === 1
                                label: qsTr("AMD 光流省性能档")
                                hint: qsTr("纯开画质增强时可减半光流分辨率、明显降低 4K 掉帧（与补帧页同步）")
                                VSwitch {
                                    objectName: "list-nr-amd-half-shortcut"
                                    checked: veyra.amdFlowHalf
                                    onToggled: checked => veyra.amdFlowHalf = checked
                                }
                            }

                            VAccordion {
                                objectName: "list-global-protection"
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                visible: veyra.nodeMode===0
                                title: qsTr("NR 全局保护区域")
                                glyph: "shield"; hue: Theme.accent
                                summary: qsTr("区域内排除所有 NR 层")
                                on: veyra.protectionEnabled
                                onToggled: on=>veyra.protectionEnabled=on
                                MaskEditor { namePrefix: "list-protection" }
                            }
                        }

                        // Beauty: face restore and skin smoothing, after the whole NR group
                        // (and its protection). Layers run in order; one face detection
                        // serves all of them.
                        VAccordion {
                            id: beautyStage
                            objectName: "list-beauty-stage"
                            Layout.fillWidth: true
                            glyph: "heart"
                            hue: "#FF8FBF"
                            title: qsTr("美颜")
                            summary: veyra.beautyLayers.length === 0 ? qsTr("未添加美颜层 · 人脸原画保护与磨皮")
                                     : !veyra.beautyAnyEnabled ? qsTr("已关闭")
                                     : veyra.beautyStatus.length > 0 ? veyra.beautyStatus
                                     : veyra.beautyLayers.length + qsTr(" 层依次处理")
                            enabledSwitch: veyra.beautyLayers.length > 0
                            switchObjectName: "list-beauty-master"
                            on: veyra.beautyAnyEnabled
                            bypassed: veyra.beautyLayers.length > 0 && !veyra.beautyAnyEnabled
                            onToggled: on => veyra.setAllBeautyEnabled(on)
                            headerActions: VTag { text: qsTr("实验"); kind: "exp" }
                            Repeater {
                                model: veyra.beautyLayers.length
                                delegate: BeautyLayerCard {
                                    id: beautyCard
                                    required property int index
                                    Layout.topMargin: 4
                                    layerData: veyra.beautyLayers[index]
                                    layerNumber: index + 1
                                }
                            }
                            AddLayerButton {
                                objectName: "list-beauty-add"
                                full: veyra.beautyLayers.length >= 6
                                label: qsTr("+  添加美颜层")
                                note: full ? qsTr("（最多 6 层）") : qsTr("（新层默认关闭 · 最多 6 层）")
                                onAdd: { root.markBeautyPop(veyra.beautyLayers.length + 1); root.selectedEffect = veyra.addEffect("beauty") }
                            }
                            // The detection every layer shares, drawn once for the group.
                            BeautyEditor {
                                id: beautyDetectionPanel
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                visible: veyra.beautyLayers.length > 0
                                namePrefix: "list-beauty-detection"
                                // Only the detection rows: no layer's values here.
                                params: ({})
                                detection: veyra.beautyDetection
                                status: veyra.beautyStatus
                                detectionOnly: true
                                onDetectionEdited: (key, amount) => veyra.setBeautyDetection(key, amount)
                            }
                        }

                        // A refused edit explains itself here rather than in a modal.
                        Text {
                            Layout.fillWidth: true
                            visible: !veyra.chainValid
                            text: veyra.chainError
                            color: Theme.err
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsSmall
                            wrapMode: Text.WordWrap
                        }
                    }

                    // --- 补帧 -------------------------------------------------
                    // pages-pro.js fg tab: one 补帧 card with its switch ("始终在所有
                    // 画质效果之后"), the optical-flow and presentation groups nested
                    // as sub-panels. Backend choices share the node editor's
                    // bridge contract; FSR 4 requests never silently become 3.1.
                    ColumnLayout {
                        id: fgCol
                        Layout.fillWidth: true
                        spacing: 6
                        visible: root.tab === "fg"
                        objectName: "list-fg-group"

                        VAccordion {
                            id: fgCard
                            objectName: "list-fg-card"
                            readonly property var backendOption: veyra.fgBackendChoices.find(o => o.id === veyra.fgBackendName)
                            instantExpansion: root.onboardingActive
                            Layout.fillWidth: true
                            glyph: "layers"
                            hue: "#3DDC84"
                            title: qsTr("AI 补帧")
                            summary: !switchAvailable ? Support.reason(veyra, "frame-generation") :
                                     qsTr("始终在所有画质效果之后") + (veyra.fgEnabled
                                     ? " · " + veyra.fgMultiplier + "X " + Support.fgBackendShortLabel(backendOption)
                                     : qsTr(" · 已关闭"))
                            switchObjectName: "list-fg-enabled"
                            switchAvailable: veyra.fgEnabled || Support.available(veyra, "frame-generation")
                            headerActions: Row {
                                spacing: 4
                                VTag {
                                    visible: (veyra.fgEffectiveBadge || "").length > 0
                                    text: veyra.fgEffectiveBadge || ""
                                    kind: "warn"
                                }
                                VTag {
                                    visible: veyra.running === true && veyra.applying !== true && veyra.fgEnabled === true && veyra.fgActive === false
                                    text: qsTr("未生效")
                                    kind: "warn"
                                }
                            }
                            on: veyra.fgEnabled
                            onToggled: on => veyra.fgEnabled = on
                            open: true

                            VRow {
                                label: qsTr("补帧方式")
                                hint: veyra.fgProviderText
                                VSelect {
                                    id: fgBackendSelect
                                    objectName: "list-fg-backend"
                                    options: veyra.fgBackendChoices
                                    value: (fgCard.backendOption || options[0] || {}).label || ""
                                    displayValue: Support.fgBackendShortLabel(selectedOption) || value
                                    onPicked: id => veyra.fgBackendName = id
                                }
                            }
                            AnrDownloadRow {}
                            VRow {
                                label: qsTr("补帧运动来源")
                                visible: veyra.fgBackendName !== "vfg"
                                hint: veyra.amdFlowObjectForcesMotion ? qsTr("AMD 前景稳流已选用光流") :
                                    qsTr("XeSS 默认零运动；FSR 仍有自身的光流计算")
                                VSeg {
                                    objectName: "list-fg-motion"
                                    enabled: !veyra.amdFlowObjectForcesMotion
                                    options: [{id:"0",label:qsTr("零运动")},{id:"1",label:qsTr("光流")}]
                                    current: String(veyra.fgMotionSource)
                                    onPicked: id => veyra.fgMotionSource = Number(id)
                                }
                            }
                            VRow {
                                label: qsTr("倍率")
                                // 档位与作者原版一致（只有数字档）；自动选择由下方独立开关控制。
                                hint: veyra.fgDisplayHint.length > 0 ? veyra.fgDisplayHint : veyra.fgMaxMultiplier + qsTr("X 为上限")
                                hintColor: veyra.fgDisplayHint.length > 0 ? Theme.warn : Theme.t3
                                VSeg {
                                    visible: veyra.fgBackendName !== "vfg"
                                    options: veyra.fgMultiplierChoices
                                    current: String(veyra.fgMultiplier)
                                    onPicked: id => veyra.fgMultiplier = parseInt(id)
                                }
                                VSelect {
                                    objectName: "list-vfg-multiplier"
                                    visible: veyra.fgBackendName === "vfg"
                                    options: veyra.fgMultiplierChoices
                                    value: String(veyra.fgMultiplier) + "X"
                                    onPicked: id => veyra.fgMultiplier = Number(id)
                                }
                            }
                            VRow {
                                label: qsTr("性能优化版")
                                visible: veyra.fgBackendName === "vfg"
                                enabled: !veyra.vfgPerfOptimizedLocked && veyra.vfgPerfOptimizedAvailable
                                opacity: enabled ? 1 : 0.72
                                hint: veyra.vfgPerfOptimizedLocked
                                    ? qsTr("AMD 显卡固定使用性能优化版（DirectML + HLSL 缓存引擎），不支持关闭")
                                    : !veyra.vfgPerfOptimizedAvailable
                                        ? qsTr("未检测到 DirectML / ONNX Runtime 运行组件，当前自动回退原版 CUDA VFG")
                                        : veyra.vfgPerfOptimized
                                            ? qsTr("默认开启 · 高/中档使用 DirectML + HLSL 缓存引擎（3X 及以上大幅提速、免补丁调节光流分辨率）；关闭可回到原版 CUDA VFG")
                                            : qsTr("已关闭 · 当前使用原版 NVIDIA CUDA VFG；开启后高/中档将改用 DirectML + HLSL 缓存引擎提速")
                                VSwitch {
                                    objectName: "list-vfg-perf-optimized"
                                    checked: veyra.vfgPerfOptimized
                                    enabled: !veyra.vfgPerfOptimizedLocked && veyra.vfgPerfOptimizedAvailable
                                    onToggled: checked => veyra.vfgPerfOptimized = checked
                                }
                            }
                            VRow {
                                label: qsTr("分区补帧")
                                visible: ["dlss", "vfg"].includes(veyra.fgBackendName)
                                enabled: veyra.fgAreasAvailable || veyra.fgAreas
                                opacity: enabled ? 1 : 0.5
                                hint: veyra.fgAreasHint
                                VSwitch { objectName: "list-fg-areas"; checked: veyra.fgAreas; onToggled: checked => veyra.fgAreas = checked }
                            }
                            VRow {
                                label: qsTr("输出帧率")
                                visible: ["dlss", "vfg"].includes(veyra.fgBackendName) && veyra.fgAreas && veyra.fgAreasAvailable
                                hint: veyra.fgTargetFps > 0 ? qsTr("分区补帧直接补到这个帧率；片源帧率的整数倍最均匀") : qsTr("片源帧率 × 上面的倍率")
                                VSelect {
                                    objectName: "list-fg-target-fps"
                                    options: veyra.fgTargetFpsChoices
                                    value: (options.find(o => o.id === String(veyra.fgTargetFps)) || options[0] || {}).label || ""
                                    onPicked: id => veyra.fgTargetFps = Number(id)
                                }
                            }
                            VRow {
                                label: qsTr("DLSS 性能模式")
                                visible: veyra.fgBackendName === "dlss"
                                enabled: veyra.dlssgLiteAvailable
                                opacity: enabled ? 1 : 0.5
                                hint: veyra.dlssgLiteHint
                                VSwitch {
                                    objectName: "list-dlssg-lite"
                                    checked: veyra.dlssgLite
                                    onToggled: checked => veyra.dlssgLite = checked
                                }
                            }
                            VRow {
                                label: qsTr("VFG 补帧画质")
                                visible: veyra.fgBackendName === "vfg"
                                hint: veyra.vfgPerfOptimizedLocked
                                    ? qsTr("AMD 显卡当前支持 VFG 高档与中档（DirectML + HLSL 性能优化版）")
                                    : qsTr("高：边缘最稳（30→60 推荐）· 混合：关键帧高画质、过渡帧省性能（3X/4X 推荐）· 中 / 低：显卡吃紧时用")
                                VSelect {
                                    objectName: "list-vfg-quality"
                                    options: veyra.vfgQualityChoices
                                    value: {
                                        const cur = String(veyra.vfgQuality)
                                        const hit = options.find(o => o.id === cur)
                                        return hit ? hit.label : (options[0] ? options[0].label : "")
                                    }
                                    onPicked: id => veyra.vfgQuality = Number(id)
                                }
                            }
                            Rectangle {
                                objectName: "list-vfg-ada-lock-banner"
                                visible: veyra.fgBackendName === "vfg" && !!veyra.vfgAdaMediumLocked
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                Layout.bottomMargin: 4
                                implicitHeight: listVfgAdaLockCol.implicitHeight + 16
                                radius: Theme.rCtl
                                color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, Theme.light ? 0.13 : 0.14)
                                border.width: 1
                                border.color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, Theme.light ? 0.40 : 0.42)
                                ColumnLayout {
                                    id: listVfgAdaLockCol
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        VIcon { name: "alert"; size: 13; color: Theme.warn }
                                        Text {
                                            Layout.fillWidth: true
                                            text: qsTr("已记录 VFG 中档显存故障锁")
                                            color: Theme.warn
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.fsBody
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                        VButton {
                                            objectName: "list-vfg-ada-clear-lock"
                                            text: qsTr("清除锁低记录")
                                            ghost: true
                                            onClicked: if (veyra.clearVfgAdaMediumLock) veyra.clearVfgAdaMediumLock()
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: qsTr("此前检测到当前显卡和驱动运行 VFG 中档时触发 CUDA 显存访问错误，已自动避开中档（保留高档或改用低档）。更新驱动或重启显卡设备后可清除记录重试。")
                                        color: Theme.t2
                                        font.family: Theme.fontUi
                                        font.pixelSize: Theme.fsSmall
                                    }
                                }
                            }
                            Rectangle {
                                objectName: "list-vfg-ada-caution-banner"
                                visible: veyra.fgBackendName === "vfg" && !!veyra.isAdaGpu && !veyra.vfgAdaMediumLocked && ((veyra.vfgQuality === 1 && !(veyra.vfgPerfOptimized && veyra.vfgPerfOptimizedAvailable)) || veyra.vfgQuality === 3 || veyra.vfgQuality === 5)
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                Layout.bottomMargin: 4
                                implicitHeight: listVfgAdaCautionCol.implicitHeight + 16
                                radius: Theme.rCtl
                                color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, Theme.light ? 0.10 : 0.11)
                                border.width: 1
                                border.color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, Theme.light ? 0.32 : 0.34)
                                ColumnLayout {
                                    id: listVfgAdaCautionCol
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 3
                                    RowLayout {
                                        spacing: 6
                                        VIcon { name: "info"; size: 13; color: Theme.warn }
                                        Text {
                                            text: qsTr("RTX 40（Ada）VFG 中档兼容提示")
                                            color: Theme.warn
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.fsBody
                                            font.weight: Font.DemiBold
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: qsTr("NVIDIA VFG SDK 1.3.0 的中档模型在部分 RTX 40 冷启动驱动状态下可能触发 CUDA 700 显存故障。建议优先选用「高」「高+低」或「低」档；若中档异常，可在设备管理器重启显卡设备或重启 Veyra 后改用高/低档。")
                                        color: Theme.t2
                                        font.family: Theme.fontUi
                                        font.pixelSize: Theme.fsSmall
                                    }
                                }
                            }
                            Rectangle {
                                objectName: "list-fg-effective-banner"
                                visible: (veyra.fgEffectiveBadge || "").length > 0
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                Layout.bottomMargin: 4
                                implicitHeight: fgEffCol.implicitHeight + 16
                                radius: Theme.rCtl
                                color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, Theme.light ? 0.13 : 0.14)
                                border.width: 1
                                border.color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, Theme.light ? 0.40 : 0.42)
                                ColumnLayout {
                                    id: fgEffCol
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 3
                                    RowLayout {
                                        spacing: 6
                                        VIcon { name: "alert"; size: 13; color: Theme.warn }
                                        Text {
                                            text: veyra.fgEffectiveBadge || ""
                                            color: Theme.warn
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.fsBody
                                            font.weight: Font.DemiBold
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: veyra.fgEffectiveDetail || ""
                                        color: Theme.t2
                                        font.family: Theme.fontUi
                                        font.pixelSize: Theme.fsSmall
                                    }
                                }
                            }
                            VRow {
                                label: qsTr("VFG 渲染分辨率")
                                visible: veyra.fgBackendName === "vfg" && (veyra.vfgQuality === 1 || veyra.vfgQuality === 3 || veyra.vfgQuality === 5)
                                hint: qsTr("提高「中」档内部运动计算分辨率（默认 540p）：720p/864p 可显著消除树叶与文字模糊且低占用；1080p 适合慢镜头，极快镜头下可能缩小运动捕捉范围（支持 RTX 30 / 40 / 50 与 AMD 显卡）")
                                VSelect {
                                    objectName: "list-vfg-flow-resolution"
                                    options: [
                                        {id:"540", label:qsTr("540p（默认）")},
                                        {id:"720", label:qsTr("720p（高清节能）")},
                                        {id:"864", label:qsTr("864p（推荐甜点）")},
                                        {id:"1080", label:qsTr("1080p（极致清晰）")}
                                    ]
                                    value: {
                                        const cur = String(veyra.vfgFlowResolution)
                                        const hit = options.find(o => o.id === cur)
                                        return hit ? hit.label : options[0].label
                                    }
                                    onPicked: id => veyra.vfgFlowResolution = Number(id)
                                }
                            }
                            VRow {
                                label: qsTr("VFG 渲染分辨率")
                                visible: veyra.fgBackendName === "vfg" && veyra.vfgQuality === 2
                                readonly property bool nativeDmlScale: veyra.vfgPerfOptimized && veyra.vfgPerfOptimizedAvailable
                                hint: nativeDmlScale
                                    ? qsTr("调节「高」档内部光流短边（性能优化版原生支持，无需修改二进制）：540p 为原画质默认；480p/384p 可显著降低显卡负载")
                                    : qsTr("实验选项：降低「高」档内部光流短边以节省显卡占用（默认 540p 原画质；如发现果冻或鬼影请切回 540p 默认）")
                                VSelect {
                                    objectName: "list-vfg-high-flow-resolution"
                                    options: parent.nativeDmlScale ? [
                                        {id:"540", label:qsTr("540p（默认）")},
                                        {id:"480", label:qsTr("480p（节能推荐）")},
                                        {id:"448", label:qsTr("448p（省显卡）")},
                                        {id:"416", label:qsTr("416p（轻载）")},
                                        {id:"384", label:qsTr("384p（极速）")}
                                    ] : [
                                        {id:"540", label:qsTr("540p（默认）")},
                                        {id:"480", label:qsTr("480p（节能 · 实验）")},
                                        {id:"448", label:qsTr("448p（省显卡 · 实验）")}
                                    ]
                                    value: {
                                        const cur = String(veyra.vfgHighFlowResolution)
                                        const hit = options.find(o => o.id === cur)
                                        return hit ? hit.label : options[0].label
                                    }
                                    onPicked: id => veyra.vfgHighFlowResolution = Number(id)
                                }
                            }
                            VRow {
                                objectName: "list-fg-smooth"
                                visible: veyra.fgEnabled && veyra.fgBackendName === "vfg"
                                label: qsTr("补帧丝滑")
                                hint: qsTr("默认关闭。与「60→30（智能兼容）」去重绑定，开启后自动切换；仅采集卡 2X 补帧生效：游戏自身掉帧导致帧对拉长时临时补 3X 让画面均匀，代价是约增加 16.7 ms 延迟，拉长帧对会多生成一帧。")
                                VSwitch {
                                    objectName: "list-fg-smooth-switch"
                                    checked: veyra.fgSmooth === true
                                    onToggled: v => { veyra.fgSmooth = v }
                                }
                            }
                            VRow {
                                visible: veyra.fgEnabled
                                enabled: veyra.fgBackendName !== "xess"
                                opacity: enabled ? 1 : 0.45
                                label: qsTr("画面边缘修补")
                                hint: qsTr("默认关闭 · 高速移动时修补画面四周刚进出画面的内容（重影、错位块），纯 VFG 下采用超轻边缘算法不占光流引擎。XeSS 补帧不支持。")
                                VSwitch {
                                    objectName: "list-fg-border-guard"
                                    checked: veyra.edgeRepair
                                    onToggled: checked => veyra.edgeRepair = checked
                                }
                            }
                            VSubGroup {
                                id: fgFlowGroup
                                objectName: "list-fg-flow-group"
                                instantExpansion: root.onboardingActive
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                label: qsTr("运动追踪（光流）与边缘保护")
                                count: veyra.opticalFlowChoice === 1 ? 7 : 4
                                expanded: true
                                VRow {
                                    label: qsTr("光流算法")
                                    hint: qsTr("补帧与画质增强共用 · 每帧只算一次")
                                    VSelect {
                                        objectName: "list-flow-choice"
                                        options: [Support.option(veyra,"0","NVIDIA NVOF","flow0"),Support.option(veyra,"1","AMD FidelityFX","flow1")]
                                        value: options[veyra.opticalFlowChoice]?.label ?? (veyra.opticalFlowChoice === 2 ? qsTr("GPU DIS 已移除，请重选") : qsTr("未知配置"))
                                        onPicked: id => veyra.setOpticalFlowChoice(Number(id))
                                    }
                                }
                                VRow {
                                    label: qsTr("人物边缘防重影（边缘神盾）")
                                    hint: qsTr("减少 DLSS / FSR / ANR 及光流模式 XeSS 补帧时的人物边缘撕裂与果冻感（VFG 无需开启）")
                                    VSwitch {
                                        objectName: "list-edge-aegis"
                                        checked: veyra.edgeAegis
                                        onToggled: checked => veyra.edgeAegis = checked
                                    }
                                }
                                VRow {
                                    label: qsTr("AMD 光流省性能档")
                                    hint: qsTr("降低动态计算分辨率（约省 50% 光流耗时），4K 仅开画质增强或显卡吃紧时开可明显减掉帧")
                                    visible: veyra.opticalFlowChoice === 1
                                    VSwitch {
                                        objectName: "list-amd-half"
                                        checked: veyra.amdFlowHalf
                                        onToggled: checked => veyra.amdFlowHalf = checked
                                    }
                                }
                                VRow {
                                    label: qsTr("建筑/周期纹理稳流")
                                    hint: qsTr("多尺度金字塔仿射平面 + 48px 平滑滤波与 1/4 分辨率 XeSS 运动场，免着色器编译等待，推荐用于第三人称人物头肩与围栏/玻璃幕墙等重复纹理")
                                    visible: veyra.opticalFlowChoice === 1
                                    VSwitch {
                                        objectName: "list-amd-flow-pyramid"
                                        checked: veyra.amdFlowPyramid
                                        onToggled: checked => veyra.amdFlowPyramid = checked
                                    }
                                }
                                VRow {
                                    label: qsTr("AMD 前景稳流")
                                    hint: qsTr("在平滑稳流基础上叠加前景轮廓分割与深度分离（object-8），进一步压低背景拖影；首次启用需编译前景着色器，编译期间自动以平滑稳流过渡")
                                    visible: veyra.opticalFlowChoice === 1
                                    VSwitch {
                                        objectName: "list-amd-flow-object"
                                        checked: veyra.amdFlowObject
                                        onToggled: checked => veyra.amdFlowObject = checked
                                    }
                                }
                                VRow {
                                    label: qsTr("运动估算质量")
                                    VSeg {
                                        objectName: "list-flow-quality"
                                        options: [{ id: "0", label: qsTr("性能") }, { id: "1", label: qsTr("平衡") }, { id: "2", label: qsTr("质量") }]
                                        current: String(veyra.flowQuality)
                                        onPicked: id => veyra.flowQuality = Number(id)
                                    }
                                }
                                DedupModeRow { id: dedupRow; backend: veyra; namePrefix: "list" }
                            }
                            NvidiaLowLatencyEditor { namePrefix: "list" }
                            VRow {
                                visible: !veyra.nvidiaLowLatencyAvailable
                                label: qsTr("低延迟队列")
                                // XeSS owns Present for its generated frames, so the
                                // presenter turns the queue off (VideoPresenter.cpp).
                                hint: veyra.presentationOwned ? qsTr("XeSS 自行调度呈现，此项当前不生效，选择会保留") : qsTr("减少处理排队")
                                VSwitch {
                                    objectName: "list-low-queue"
                                    checked: veyra.fgLowQueue
                                    onToggled: checked => veyra.fgLowQueue = checked
                                }
                            }
                        }

                        HudProtectControl {
                            objectName: "list-hud-protect"
                            namePrefix: "list"
                            expanded: veyra.hudAllEffects || veyra.hudLock || veyra.hudProtect > 0
                                      || veyra.subtitleHold === true || veyra.fgAntiFlicker === true
                        }
                    }

                    // --- 色彩 -------------------------------------------------
                    // The same real-instance editor is used by the node inspector.
                    ColourPanel {
                        id: colourPanel
                        Layout.fillWidth: true
                        visible: root.tab === "color"
                        api: veyra
                    }

                    // --- 声音 -------------------------------------------------
                    ProAudioPanel {
                        id: audioCol
                        Layout.fillWidth: true
                        visible: root.tab === "audio"
                    }

                    // --- 显示 -------------------------------------------------
                    ProDisplayPanel {
                        id: displayCol
                        Layout.fillWidth: true
                        visible: root.tab === "display"
                    }

                    Item { Layout.preferredHeight: 12 }
                }
            }

            // Crisp top divider separating scrollable inspector body from pinned status footer.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.stroke
            }

            // .insp-foot
            RowLayout {
                id: inspFooter
                objectName: "pro-inspector-footer"
                Layout.fillWidth: true
                Layout.margins: insp.height < 240 ? 6 : 10
                spacing: 8
                VDot { Layout.alignment: Qt.AlignTop; Layout.topMargin: 5; off: !veyra.running; warn: veyra.captureRecovering; err: veyra.failed }
                Text {
                    id: inspectorStatus
                    objectName: "pro-inspector-status"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: veyra.statusText
                    color: Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsSmall
                    wrapMode: Text.Wrap
                    maximumLineCount: insp.height < 240 ? 1 : 4
                    elide: Text.ElideRight
                    HoverHandler { id: inspectorStatusHover }
                    ToolTip.visible: inspectorStatusHover.hovered && inspectorStatus.truncated
                    ToolTip.text: inspectorStatus.text
                }
                VButton {
                    objectName: "pro-reset-current-page"
                    Layout.alignment: Qt.AlignTop
                    ghost: true
                    text: qsTr("全部还原")
                    tip: qsTr("还原画质、补帧与色彩设置")
                    onClicked: destroyConfirm.ask(qsTr("还原全部画质设置？"),
                        qsTr("将关闭并清除所有 NR 层、美颜层、超分、补帧、HDR、色彩、抗锯齿、遮罩与稳定设置，无法撤销。音频与显示设置不受影响。"),
                        qsTr("全部还原"), () => veyra.resetCurrentPage())
                }
            }
        }

        // Pinned non-layout overlay callout for sustained FG overload: never resizes
        // videoViewport, never cuts a videoCover hole over the native HWND, and never
        // shifts inspector scroll position.
        Rectangle {
            id: fgDowngradeCallout
            objectName: "fg-downgrade-callout"
            z: 20
            property string dismissedLabel: ""
            readonly property string label: veyra.fgDowngradeLabel || ""
            readonly property string resetKey: String(veyra.running === true) + "|" + String(veyra.sourceTitle || "")
                + "|" + String(veyra.fgEnabled === true) + "|" + String(veyra.fgBackendName || "")
                + "|" + String(veyra.fgMultiplier || 0) + "|" + String(veyra.vfgQuality || 0)
                + "|" + String(veyra.vfgFlowResolution || 0) + "|" + String(veyra.vfgHighFlowResolution || 0)
                + "|" + String(veyra.fgSmooth === true)
                + "|" + String(veyra.srEnabled === true) + "|" + String(veyra.nrAnyEnabled === true)
                + "|" + String((veyra.chain || []).length)
            onResetKeyChanged: dismissedLabel = ""
            onLabelChanged: if (label.length === 0) dismissedLabel = ""
            visible: label.length > 0 && label !== dismissedLabel && insp.height >= 160
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            anchors.bottomMargin: inspFooter.height + (insp.height < 240 ? 12 : 20) + 8
            height: fgCalloutRow.implicitHeight + 16
            radius: Theme.rCtl
            color: Theme.light ? Qt.rgba(0.99, 0.96, 0.90, 0.97) : Qt.rgba(0.16, 0.12, 0.08, 0.96)
            border.width: 1
            border.color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, Theme.light ? 0.50 : 0.55)
            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }
            RowLayout {
                id: fgCalloutRow
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 6
                anchors.topMargin: 8
                anchors.bottomMargin: 8
                spacing: 8
                VIcon { name: "alert"; size: 15; color: Theme.warn; Layout.alignment: Qt.AlignVCenter }
                VButton {
                    objectName: "fg-one-click-downgrade"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    primary: true
                    text: fgDowngradeCallout.label
                    tip: fgDowngradeCallout.label
                    onClicked: {
                        if (veyra.applyFgDowngrade) veyra.applyFgDowngrade()
                    }
                }
                VButton {
                    objectName: "fg-downgrade-dismiss"
                    icon: true
                    ghost: true
                    iconName: "x"
                    implicitWidth: 26
                    implicitHeight: 26
                    tip: qsTr("收起")
                    onClicked: fgDowngradeCallout.dismissedLabel = fgDowngradeCallout.label
                }
            }
        }
    }

    // Test hook (--menu, motion probe "menu"): open a header menu from its button.
    function openTestMenu(name) {
        if (name === "source") sourceMenu.openAt(sourceBtn, "down")
        else if (name === "preset") presetMenu.openAt(presetBtn, "down")
        else if (name === "subtitle") proCcMenu.openAt(proCcButton, "up")
    }
    readonly property real testMenuScale: sourceMenu.motionScale

    // The pill's 字幕 / 音轨 menus, for the video bar's buttons.
    VMenu {
        id: proOnlineQualityMenu
        objectName: "pro-online-quality-menu"
        title: qsTr("在线清晰度")
        items: ((veyra.onlineStreamState && veyra.onlineStreamState.qualities) || []).map(q => ({
            label: q.label || q.badge || "",
            note: [q.videoCodec, q.audioCodec].filter(Boolean).join(" · "),
            tag: q.dolbyVision ? "DoVi" : (q.hdr ? "HDR" : ""),
            checked: q.selected === true,
            qIndex: q.index
        }))
        onPicked: (i, o) => {
            if (o.qIndex !== undefined && typeof veyra.selectOnlineQuality === "function")
                veyra.selectOnlineQuality(o.qIndex)
        }
    }
    VMenu {
        id: proCcMenu
        objectName: "pro-subtitle-menu"
        title: qsTr("字幕")
        items: (veyra.isCapture ? [] : [{ label: qsTr("关闭", "off"), checked: veyra.subtitlePrimary < 0, track: -1 }]
            .concat(veyra.subtitleTracks.map(t => ({ label: t.label, note: t.note, track: t.index,
                                                     disabled: !t.usable, checked: t.index === veyra.subtitlePrimary })))
            .concat([{ label: qsTr("加载外部字幕…"), icon: "import", act: "load" },
                     { sep: true }]))
            .concat(veyra.onlineStreamState && veyra.onlineStreamState.active && veyra.onlineStreamState.hasDanmaku
                ? [{ label: qsTr("弹幕 / 实时聊天"), checked: veyra.danmakuEnabled === true, act: "danmaku" }]
                : [])
            .concat([{ label: qsTr("游戏字幕增强"), note: veyra.gameSubStatus || veyra.gameSubDatabaseName,
                         checked: veyra.gameSubEnabled, act: "gamesub" },
                     { label: qsTr("字幕设置…"), note: qsTr("字体、字号、描边、位置、延时"), icon: "type", act: "dlg" },
                     { label: qsTr("实时翻译设置…"), icon: "type", act: "translation" }])
        onPicked: (i, o) => {
            if (o.act === "load") veyra.loadSubtitleDialog()
            else if (o.act === "danmaku") veyra.danmakuEnabled = !veyra.danmakuEnabled
            else if (o.act === "gamesub") veyra.gameSubEnabled = !veyra.gameSubEnabled
            else if (o.act === "dlg") root.requestDialog("subtitle")
            else if (o.act === "translation") root.requestDialog("translation")
            else if (o.track !== undefined) veyra.subtitlePrimary = o.track
        }
    }
    PlayerAudioMenu {
        id: proAudioMenu
        objectName: "pro-audio-menu"
        backend: veyra
        onSettingsRequested: root.requestDialog("audio")
    }
    // pages-pro.js data-srcbtn: the open source first (checked), then the ways in.
    VMenu {
        id: sourceMenu
        title: qsTr("片源")
        items: (veyra.sourceName.length > 0
                ? [{ label: (veyra.isCapture ? qsTr("采集卡 · ") : "") + veyra.sourceName, note: veyra.sourceSummary,
                     checked: true, icon: "video", act: "" }] : [])
            .concat([{ label: qsTr("打开文件…"), icon: "folder", act: "file" },
                { label: qsTr("播放地址…"), icon: "cast", act: "network" },
                     { label: qsTr("PS5 串流…"), icon: "gamepad", act: "ps5" },
                     { label: qsTr("PC 串流…"), icon: "cast", act: "moonlight" },
                     { label: qsTr("Xbox 串流…"), icon: "gamepad", act: "xbox" },
                     { label: qsTr("屏幕捕获…"), icon: "monitor", act: "screen" },
                     { sep: true },
                     { label: qsTr("采集卡设置…"), icon: "settings", act: "capture" }])
        onPicked: (i, o) => {
            if (o.act === "file") veyra.openFileDialog()
            else if (o.act === "network") veyra.openNetworkDialog()
            else if (o.act === "ps5") veyra.openPs5Dialog()
            else if (o.act === "moonlight") veyra.openMoonlightDialog()
            else if (o.act === "xbox") veyra.openXboxDialog()
            else if (o.act === "screen") veyra.openScreenCaptureDialog()
            else if (o.act === "capture") veyra.openCaptureDialog()
        }
    }
    // The design puts 另存为 / 管理 in the professional page's preset menu.
    // presets.js VY.presetMenu(app, anchor, 'list').
    VMenu {
        id: presetMenu
        title: veyra.nodeMode === 1 ? qsTr("节点预设") : qsTr("预设与场景方案")
        readonly property var scenarios: veyra.nodeMode === 0
            ? (veyra.scenarioPresets || []).map(s => ({ label: s.label, note: s.note, tag: qsTr("方案"), scenario: s.id }))
            : []
        items: (scenarios.length > 0 ? [{ head: qsTr("推荐场景方案（按显卡自动适配）") }].concat(scenarios).concat([{ head: qsTr("已保存与内置预设") }]) : [])
            .concat(veyra.presets.filter(p => p.nodeMode === (veyra.nodeMode === 1))
                .map(p => ({ label: p.name, note: p.note, checked: p.name === veyra.currentPresetName,
                             tag: p.builtin ? qsTr("内置") : "", preset: p.index })))
            .concat([{ sep: true },
                     { label: qsTr("把当前设置另存为预设…"), icon: "plus", act: "save" },
                     { label: qsTr("管理预设…"), note: qsTr("重命名 · 复制 · 删除"), icon: "settings", act: "manage" }])
        onPicked: (i, o) => {
            if (o.act) root.requestDialog(o.act)
            else if (o.scenario) veyra.applyScenarioPreset(o.scenario)
            else veyra.applyPresetIndex(o.preset)
        }
    }

    // pages-pro.js layer "更多": copy as a new layer, back to defaults, remove.
    VMenu {
        id: nrLayerMenu
        objectName: "nr-layer-menu"
        property Item layer: null
        title: layer ? layer.title : ""
        items: layer ? [
            { label: qsTr("复制为新层"), icon: "dup", act: "dup", disabled: veyra.nrLayers.length >= 4 },
            { label: qsTr("恢复默认"), icon: "reset", act: "reset" },
            { label: qsTr("删除这一层"), icon: "trash", act: "del", disabled: veyra.nrLayers.length <= 1 || layer.layerData.stackRequired }
        ] : []
        onPicked: (i, o) => {
            const card = layer
            if (!card) return
            const nodeIndex = card.layerData.index
            if (o.act === "dup") { root.markPop(card.layerNumber + 1); root.selectedEffect = veyra.duplicateNrLayer(nodeIndex) }
            else if (o.act === "reset") destroyConfirm.askReset(card.title, () => veyra.resetNrLayer(nodeIndex))
            else if (o.act === "del") {
                if (card.layerData.stackRequired) veyra.removeEffect(nodeIndex)
                else root.confirmRemoveLayer(card,
                                             () => card.bye(() => veyra.removeEffect(nodeIndex)))
            }
        }
    }

    // A beauty layer's "更多": copy, move within the group, back to defaults, remove.
    VMenu {
        id: beautyLayerMenu
        objectName: "beauty-layer-menu"
        property Item layer: null
        title: layer ? qsTr("美颜层 ") + layer.layerNumber : ""
        items: layer ? [
            { label: qsTr("复制为新层"), icon: "dup", act: "dup", disabled: veyra.beautyLayers.length >= 6 },
            { label: qsTr("上移"), icon: "left", act: "up", disabled: layer.layerNumber <= 1 },
            { label: qsTr("下移"), icon: "right", act: "down", disabled: layer.layerNumber >= veyra.beautyLayers.length },
            { label: qsTr("恢复默认"), icon: "reset", act: "reset" },
            { label: qsTr("删除这一层"), icon: "trash", act: "del" }
        ] : []
        onPicked: (i, o) => {
            const card = layer
            if (!card) return
            const nodeIndex = card.layerData.index
            if (o.act === "dup") { root.markBeautyPop(card.layerNumber + 1); root.selectedEffect = veyra.duplicateBeautyLayer(nodeIndex) }
            else if (o.act === "up") veyra.moveBeautyLayer(nodeIndex, -1)
            else if (o.act === "down") veyra.moveBeautyLayer(nodeIndex, 1)
            else if (o.act === "reset") destroyConfirm.askReset(card.title, () => veyra.resetBeautyLayer(nodeIndex))
            // Let the model remove the card only after acceptance; a fade also
            // hides a retained layer when the engine refuses deletion.
            else if (o.act === "del") root.confirmRemoveLayer(card, () => veyra.removeEffect(nodeIndex))
        }
    }

    // presets.js DIALOGS.toNode / toList: the two modes side by side, then what
    // switching means. Independent configurations; the node canvas starts empty
    // the first time and keeps its chain afterwards.
    component ModeCard: Rectangle {
        id: mc
        property string glyph: ""
        property string heading: ""
        property string detail: ""
        property string tag: ""
        property bool active: false
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: modeCol.implicitHeight + 24
        radius: 12
        color: active ? Qt.rgba(1, 138 / 255, 61 / 255, 0.08) : Theme.card2
        border.width: 1
        border.color: active ? Theme.accent : Theme.stroke
        ColumnLayout {
            id: modeCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 6
            Rectangle {
                implicitWidth: 28; implicitHeight: 28; radius: 8
                color: Theme.tint(0.06)
                VIcon { anchors.centerIn: parent; name: mc.glyph; size: 14 }
            }
            Text {
                text: mc.heading
                color: Theme.t1
                font.family: Theme.fontUi; font.pixelSize: 13
                font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
            }
            Text {
                Layout.fillWidth: true
                text: mc.detail
                color: Theme.t3
                font.family: Theme.fontUi; font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
            VTag { text: mc.tag; kind: mc.active ? "acc" : "" }
        }
    }
    component Bullet: RowLayout {
        id: bl
        property string text: ""
        Layout.fillWidth: true
        spacing: 8
        Rectangle { Layout.alignment: Qt.AlignTop; Layout.topMargin: 7; implicitWidth: 4; implicitHeight: 4; radius: 2; color: Theme.t3 }
        Text {
            Layout.fillWidth: true
            text: bl.text
            color: Theme.t2
            font.family: Theme.fontUi; font.pixelSize: 12
            wrapMode: Text.WordWrap
            lineHeight: 1.25
        }
    }

    // Deleting or resetting a layer, or the whole page, cannot be undone.
    VConfirm {
        id: destroyConfirm
        objectName: "pro-destroy-confirm"
        glyph: "trash"
    }
    function confirmRemoveLayer(card, action) {
        destroyConfirm.askRemove(card.title, qsTr("这一层的全部参数会一起删除，无法撤销。"), action)
    }

    VConfirm {
        id: switchDialog
        property int targetMode: 1
        objectName: "node-switch-dialog"
        cardWidth: targetMode === 1 ? 560 : 480
        glyph: targetMode === 1 ? "nodes" : "list"
        title: targetMode === 1 ? qsTr("切换到节点模式？") : qsTr("切换回列表模式？")
        acceptText: targetMode === 1 ? qsTr("切换到节点模式") : qsTr("切换到列表模式")
        acceptIcon: targetMode === 1 ? "nodes" : "list"
        RowLayout {
            objectName: "node-switch-cards"
            visible: switchDialog.targetMode === 1
            Layout.fillWidth: true
            spacing: 8
            ModeCard {
                glyph: "list"
                heading: qsTr("列表模式")
                detail: qsTr("固定顺序：超分 → NR → 保护 → HDR → 补帧")
                tag: qsTr("当前 · 设置会原样保留")
            }
            VIcon { name: "right"; color: Theme.t3 }
            ModeCard {
                glyph: "nodes"
                heading: qsTr("节点模式")
                detail: qsTr("自由排列节点，按连线顺序运行")
                tag: qsTr("首次进入为空白画布，之后保留上次的节点链")
                active: true
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Bullet { visible: switchDialog.targetMode === 1; text: qsTr("两种模式的设置、预设完全分开保存，切回列表时恢复列表原来的设置。") }
            Bullet { visible: switchDialog.targetMode === 1; text: qsTr("切换会重建处理链，画面可能停顿几百毫秒。") }
            Bullet { visible: switchDialog.targetMode === 1; text: qsTr("节点模式按连线顺序真实执行；离线导出仅支持列表模式。") }
            Bullet { visible: switchDialog.targetMode === 0; text: qsTr("回到列表模式，恢复列表之前的设置和预设。") }
            Bullet { visible: switchDialog.targetMode === 0; text: qsTr("节点链会保留，下次切回节点模式时继续使用。") }
            Bullet { visible: switchDialog.targetMode === 0; text: qsTr("切换会重建处理链，画面可能停顿几百毫秒。") }
        }
        onAccepted: {
            veyra.nodeMode = targetMode
            if (veyra.nodeMode === targetMode) root.requestPage(targetMode === 1 ? "node" : "pro")
        }
    }

    // [data-in] entrance order from pages-pro.js.
    VRise { id: headRise; target: head; d: 0 }
    readonly property alias probeRise: headRise
    VRise { target: vwrap; d: 1 }
    VRise { target: meter1; d: 2 }
    VRise { target: meter2; d: 3 }
    VRise { target: meter3; d: 4 }
    VRise { target: insp; d: 2 }
}
