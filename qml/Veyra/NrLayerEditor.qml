// One NR editor; each parameter group independently chooses web or list.
// Both views use the same specs, bridge parameters and persistence.
import QtQuick
import QtQuick.Layouts
import "EffectSupport.js" as Support
import "NrNeuralSchema.js" as Neural

ColumnLayout {
    id: editor
    required property var layerData
    property int layerCount: 1
    property bool nrFirst: false
    // The list page owns copy/delete and the list-wide NR->SR order; the node
    // page uses its node menu and wiring instead.
    property bool listControls: true
    readonly property bool residualStack: layerData.residualStack ?? false
    // Read the previous global choice only as a migration fallback.
    function usesWeb(key) {
        const prefs = veyra.preferences
        return (prefs[key] ?? (prefs.nrWebEditor === true ? "web" : "list")) === "web"
    }
    readonly property bool residualWeb: usesWeb("nrResidualView")
    readonly property bool correctionWeb: usesWeb("nrCorrectionView")
    readonly property var inferenceResidualSpecs: [{key:"total",label:qsTr("总增强力度"),hint:qsTr("整体倍率；觉得 AI 改得太重或太轻时微调，默认 1.00"),min:0,max:5,defaultValue:1},
               {key:"darken",label:qsTr("暗部对比力度"),hint:qsTr("控制 AI 让暗处更深邃的程度；觉得画面太黑可调低"),min:0,max:3.5,defaultValue:1},
               {key:"brighten",label:qsTr("亮部提亮力度"),hint:qsTr("控制 AI 提亮高光与细节的程度；0 取消这部分提亮"),min:0,max:3.5,defaultValue:1},
               {key:"color",label:qsTr("色彩增艳力度"),hint:qsTr("控制 AI 增加色彩饱和的程度；觉得太艳或偏色可调低"),min:0,max:3.5,defaultValue:1},
               {key:"luminance",label:qsTr("明暗层次力度"),hint:qsTr("控制 AI 增强明暗立体感的程度；0 保持原明暗"),min:0,max:3.5,defaultValue:1}]
    readonly property var residualSpecs: residualStack ? [
        {key:"stackStrength",label:qsTr("叠加强度"),hint:qsTr("0 旁路这一层，1 完整叠加"),min:0,max:1,defaultValue:1},
        ...inferenceResidualSpecs.slice(1,4),
        {key:"stackLimit",label:qsTr("变化限制"),hint:qsTr("压低过强的明暗和色彩变化"),min:0,max:1,defaultValue:0},
        {key:"stackDetail",label:qsTr("细节叠加"),hint:qsTr("优先叠加边缘和纹理"),min:0,max:1,defaultValue:0}
    ] : inferenceResidualSpecs
    readonly property var correctionSpecs: [{key:"hueProtection",label:qsTr("防偏色（色相保护）"),hint:qsTr("防止人物肤色或物体偏黄偏红，保留原色相"),min:0,max:1,defaultValue:1},
                    {key:"chromaProtection",label:qsTr("防过艳（色度保护）"),hint:qsTr("限制过度的色彩增艳，保留自然小幅润色"),min:0,max:1,defaultValue:0.75},
                    {key:"neutralProtection",label:qsTr("白墙防染色"),hint:qsTr("防止白墙、白云和灰色区域被 AI 染上杂色"),min:0,max:1,defaultValue:0},
                    {key:"colorRetention",label:qsTr("原图色彩保留"),hint:qsTr("保留原图色相与饱和度；1.00 为完全保留原色"),min:0,max:1,defaultValue:0},
                    {key:"luminanceRetention",label:qsTr("原图亮度保留"),hint:qsTr("减少 AI 明暗改动；1.00 为完全保留原图亮度"),min:0,max:1,defaultValue:0},
                    {key:"shadowProtection",label:qsTr("暗部防死黑"),hint:qsTr("减少暗处被压得太黑，保留暗部细节"),min:0,max:1,defaultValue:0},
                    {key:"highlightProtection",label:qsTr("防过曝（高光保护）"),hint:qsTr("防止天空、灯光发白刺眼，保留高光层次"),min:0,max:1,defaultValue:1},
                    {key:"localCompression",label:qsTr("局部柔化保护"),hint:qsTr("同时缓和局部过强的明暗和颜色跳变"),min:0,max:1,defaultValue:0.75},
                    {key:"temporalStability",label:qsTr("时域抗闪稳定"),hint:qsTr("播放时减轻画面细微闪烁；暂停单帧不体现"),min:0,max:1,defaultValue:0.8}]
    signal edited(int nodeIndex, string key, double amount)
    signal duplicateRequested(int nodeIndex)
    signal removeRequested(int nodeIndex)
    signal resetRequested(int nodeIndex)
    signal orderEdited(bool enabled)
    signal openTuningRequested(int nodeIndex, string initialTab)
    readonly property bool amdNr: layerData.runtime === 4
    readonly property string amdRuntimeLabel: {
        const choices = veyra.nrRuntimeChoices || []
        const choice = choices.find(entry => String(entry.id) === "4")
        return choice ? choice.label : qsTr("RX 7000 / 9000 · AMD NR（实验）")
    }
    property string autoReason: ""
    readonly property bool manualSize: layerData.manualSize ?? false
    property int lastManualPercent: 100
    function updateAutoReason() {
        autoReason = veyra.nrAutoSelectionReason(layerData.index)
        if (layerData.manualSize) lastManualPercent = layerData.sizePercent ?? 100
    }
    Component.onCompleted: updateAutoReason()
    onLayerDataChanged: updateAutoReason()
    // The snapshot arrives about 60 times a second and both editor pages stay
    // loaded; a hidden editor catches up when it is shown.
    onVisibleChanged: if (visible) updateAutoReason()
    Connections {
        target: veyra
        function onSettingsChanged() { editor.updateAutoReason() }
        function onChainChanged() { editor.updateAutoReason() }
        function onSnapshotChanged() { if (editor.visible) editor.updateAutoReason() }
        function onEffectCapabilitiesChanged() { editor.updateAutoReason() }
    }
    readonly property var sizeChoices: [
        {id:"2",label:"480p"}, {id:"3",label:"720p"}, {id:"4",label:"900p"},
        {id:"0",label:qsTr("1080p · 默认")}, {id:"5",label:"1440p",disabled:amdNr,note:amdNr ? qsTr("AMD NR 最高 1080p 像素预算") : ""}, {id:"1",label:qsTr("原生"),disabled:amdNr,note:amdNr ? qsTr("AMD NR 最高 1080p 像素预算") : ""},
        {id:"6",label:qsTr("自动（按负载）"),disabled:autoReason.length>0,note:autoReason},
        {id:"manual",label:qsTr("手动")}
    ]
    readonly property string sizeLabel: manualSize ? qsTr("手动") : sizeChoices.find(o => Number(o.id) === layerData.sizePolicy)?.label ?? qsTr("未知")
    spacing: 6

    component NrValueRow: VRow {
        id: valueRow
        required property var spec
        required property double amount
        signal edited(double amount)
        property bool live: true
        property int liveInterval: 40
        property int decimals: 2
        readonly property bool dragging: rowSlider.dragging
        label: spec.label
        hint: spec.hint ?? ""
        value: (rowSlider.dragging ? rowSlider.dragValue : amount).toFixed(decimals)
        VSlider {
            id: rowSlider
            objectName: "nr-" + valueRow.spec.key
            valueFromModel: true
            live: valueRow.live
            liveInterval: valueRow.liveInterval
            inputDecimals: valueRow.decimals
            resettable: true; defaultValue: valueRow.spec.defaultValue ?? (valueRow.spec.key === "skin" ? -1 : 1)
            implicitWidth: 110
            from: valueRow.spec.min; to: valueRow.spec.max
            value: valueRow.amount
            onMoved: value => { if (valueRow.visible && valueRow.enabled) valueRow.edited(value) }
        }
    }

    Flow {
        objectName: "nr-layer-actions"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        spacing: 6
        visible: editor.listControls
        VButton {
            objectName: "nr-copy"
            text: qsTr("复制此层"); enabled: editor.layerCount < 4
            onClicked: editor.duplicateRequested(editor.layerData.index)
        }
        VButton {
            objectName: "nr-reset"
            text: qsTr("恢复默认"); ghost: true
            onClicked: if (editor.enabled) editor.resetRequested(editor.layerData.index)
        }
        VButton {
            objectName: "nr-remove"
            text: qsTr("删除此层")
            onClicked: editor.removeRequested(editor.layerData.index)
        }
    }
    VRow {
        visible: editor.residualStack || (editor.layerData.stackAvailable ?? false)
        label: qsTr("低成本残差层")
        hint: editor.residualStack && !(editor.layerData.stackHasBase ?? false)
              ? qsTr("当前旁路。将此层放到同一段的真实 NR 层之后。")
              : qsTr("复用连续 NR 段的画面变化，省去这一层的模型推理")
        VSwitch {
            objectName: "nr-residual-stack"
            checked: editor.residualStack
            onToggled: checked => editor.edited(editor.layerData.index, "residualStack", checked ? 1 : 0)
        }
    }
    VRow {
        visible: !editor.residualStack
        label: qsTr("NR 版本")
        hint: qsTr("全链共享 · 切换会重建 NR 管线")
        VSelect {
            objectName: "nr-runtime"
            value: editor.layerData.runtime === 4 ? editor.amdRuntimeLabel
                   : editor.layerData.runtime === 3 ? qsTr("RTX 50 · NVIDIA 原版")
                   : "RTX 20–50 · SF 310.9.16"
            options: veyra.nrRuntimeChoices || [{id:"2",label:"RTX 20–50 · SF 310.9.16"},{id:"3",label:qsTr("RTX 50 · NVIDIA 原版")},{id:"4",label:qsTr("RX 7000 / 9000 · AMD NR（实验）")}]
            onPicked: id => editor.edited(editor.layerData.index, "runtime", Number(id))
        }
    }
    VRow {
        objectName: "nr-performance-row"
        visible: !editor.residualStack
        label: qsTr("性能优先模型（更省显卡）")
        hint: editor.amdNr ? qsTr("开启使用轻量 Small 模型，更省显卡、帧率更稳；关闭使用原版高精度模型。")
                           : qsTr("改用轻量 AI 模型（约省 25–40% NR 耗时），4K 或中端卡吃紧时建议开；高端卡追求极致纹理可关。")
        enabled: (editor.layerData.runtime === 2 || editor.amdNr) && Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        VSwitch {
            objectName: "nr-performance"
            checked: editor.layerData.performance ?? true
            onToggled: checked => editor.edited(editor.layerData.index, "performance", checked ? 1 : 0)
        }
    }
    VRow {
        visible: !editor.residualStack
        label: qsTr("NR 运动来源")
        enabled: Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        hint: qsTr("全链共享；抗闪烁开启时仍需估算光流")
        VSeg {
            objectName: "nr-motion-source"
            options: [{id:"0",label:qsTr("零运动")},{id:"1",label:qsTr("光流")}]
            current: String(veyra.nrMotionSource)
            onPicked: id => { if (editor.enabled) veyra.nrMotionSource = Number(id) }
        }
    }
    VRow {
        objectName: "nr-nvidia-flow-grid-row"
        visible: !editor.residualStack && !veyra.isImage && !!veyra.nrUsesOpticalFlow
                 && veyra.opticalFlowChoice === 0 && Support.available(veyra, "flow0")
        enabled: Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        label: qsTr("NVIDIA 光流网格")
        hint: qsTr("全链共享 · 切换会重建光流资源")
        value: veyra.activeNvidiaFlowGrid > 0
               ? qsTr("实际网格 %1×%2").arg(veyra.activeNvidiaFlowGrid).arg(veyra.activeNvidiaFlowGrid) : ""
        VSeg {
            objectName: "nr-nvidia-flow-grid"
            options: [{id:"4",label:"4×4"},{id:"2",label:"2×2"},{id:"1",label:"1×1"}]
            current: String(veyra.nvidiaFlowGrid)
            onPicked: id => { if (editor.enabled) veyra.nvidiaFlowGrid = Number(id) }
        }
    }
    VRow {
        visible: !editor.residualStack
        label: qsTr("内部处理分辨率")
        enabled: Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        hint: qsTr("内部降采样 · 不改变输出尺寸")
        VSelect {
            objectName: "nr-resolution"
            value: editor.sizeLabel; options: editor.sizeChoices
            onPicked: id => id === "manual" ? editor.edited(editor.layerData.index, "sizePercent", editor.lastManualPercent)
                                             : editor.edited(editor.layerData.index, "sizePolicy", Number(id))
        }
    }
    VRow {
        objectName: "nr-manual-size-row"
        visible: !editor.residualStack && editor.manualSize
        enabled: Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        label: qsTr("处理比例")
        hint: qsTr("松开后应用 · 宽高同比例")
        value: Math.round(percentSlider.displayedValue) + "%"
        VSlider {
            id: percentSlider
            objectName: "nr-size-percent"
            valueFromModel: true
            resettable: true; defaultValue: 100
            implicitWidth: 110
            from: 25; to: 100; stepSize: 1
            live: false // NR dimensions rebuild GPU features: commit once on release.
            value: editor.layerData.sizePercent ?? 100
            onMoved: value => editor.edited(editor.layerData.index, "sizePercent", Math.round(value))
        }
    }
    Text {
        Layout.fillWidth: true
        visible: !editor.residualStack && editor.manualSize
        text: editor.amdNr ? qsTr("手动比例以最高 1080p 预算内的输入为基准；适用于预览与视频导出，输出尺寸不变。")
                          : qsTr("手动比例缩放该层输入的宽高；50% 约为四分之一像素。适用于预览与视频导出，输出尺寸不变。")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
    Text {
        Layout.fillWidth: true
        visible: !editor.residualStack && editor.layerData.sizePolicy === 6
        text: qsTr("自动档在预览中按增强耗时调整 100%–40%；预建实例约增加 1.7GB 显存及半秒启动时间。视频导出固定按最高 1440p 处理，输出尺寸不变。") +
              (veyra.nrAutoStatus.length > 0 ? "\n" + veyra.nrAutoStatus : "")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
    Text {
        Layout.fillWidth: true
        visible: !editor.residualStack
        text: editor.amdNr ? qsTr("AMD NR 预览与视频导出最高按内部 1080p 处理，视频保持输出尺寸；图片导出仍需符合模型尺寸预算。")
                          : qsTr("预览与视频导出都按所选内部分辨率处理，保留比例且不放大小输入，输出尺寸不变；图片导出仍完整处理。")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
    Text {
        Layout.fillWidth: true
        visible: !editor.residualStack && !editor.amdNr && editor.layerCount > 1 &&
                 (!editor.listControls || (veyra.nrLayers.length > 0 && editor.layerData.index === veyra.nrLayers[0].index))
        text: qsTr("多层 NR 可尝试前层 720p、末层 1080p；三层可尝试 480p / 720p / 1080p。降低前层分辨率会改变画面，视频导出同样按各层所选分辨率处理。")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
    VButton {
        objectName: "nr-open-tuning-window"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        primary: true
        iconName: "sparkles"
        text: qsTr("打开独立精调工作台（推荐）")
        onClicked: editor.openTuningRequested(editor.layerData.index, "core")
    }
    NrValueRow {
        visible: !editor.residualStack
        spec: ({key:"intensity",label:qsTr("模型强度"),min:0,max:1})
        enabled: Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        amount: editor.layerData.intensity
        onEdited: amount => editor.edited(editor.layerData.index, "intensity", amount)
    }
    Text {
        Layout.fillWidth: true
        visible: !editor.residualStack && (editor.amdNr || !Support.available(veyra, "nr" + editor.layerData.runtime))
        text: !Support.available(veyra, "nr" + editor.layerData.runtime) ? Support.reason(veyra, "nr" + editor.layerData.runtime) : qsTr("AMD AI 画质增强（实验）：适用于 RX 7000 / 9000（需较新 HIP 驱动）。性能优先使用轻量 Small 模型，关闭使用原模型；内部最高 1080p 像素预算，支持原生 HDR 基底增强。")
        color: Theme.t3; font.pixelSize: 11; wrapMode: Text.WordWrap
    }
    VSubGroup {
        objectName: "nr-model-group"
        visible: !editor.residualStack
        enabled: !editor.amdNr && Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        Layout.fillWidth: true
        label: qsTr("模型参数"); count: 6
        Repeater {
            model: [{key:"tone",label:qsTr("局部明暗"),min:0,max:1},
                    {key:"structure",label:qsTr("局部结构"),min:0,max:1}]
            delegate: NrValueRow {
                required property var modelData
                spec: modelData; amount: editor.layerData[modelData.key]
                onEdited: amount => editor.edited(editor.layerData.index, modelData.key, amount)
            }
        }
        VRow {
            label: qsTr("人像肤质精修")
            hint: editor.layerData.skin >= 0 ? qsTr("已自动联动智能遮罩，实时生效") : qsTr("关闭时交由模型自动处理")
            VSelect {
                objectName: "nr-skin-mode"
                value: editor.layerData.skin < 0 ? qsTr("自动") : qsTr("自定义")
                options: [{id:"-1",label:qsTr("自动")},{id:"1",label:qsTr("自定义")}]
                onPicked: id => editor.edited(editor.layerData.index,"skin",Number(id))
            }
        }
        NrValueRow {
            visible: editor.layerData.skin >= 0
            spec: ({key:"skin",label:qsTr("肤质质感强度"),min:0,max:2,defaultValue:1})
            amount: Math.max(0,editor.layerData.skin)
            onEdited: amount => editor.edited(editor.layerData.index,"skin",amount)
        }
        VRow {
            label: qsTr("画面风格（实验）")
            VSeg {
                objectName: "nr-style"
                options: [{id:"0",label:"0"},{id:"1",label:"1"},{id:"2",label:"2"}]
                current: String(editor.layerData.style)
                onPicked: id => editor.edited(editor.layerData.index,"style",Number(id))
            }
        }
        VRow {
            label: qsTr("自动遮罩（实验）")
            VSwitch {
                objectName: "nr-autoMask"
                checked: editor.layerData.autoMask
                onToggled: checked => editor.edited(editor.layerData.index,"autoMask",checked?1:0)
            }
        }
        VRow {
            label: qsTr("界面文字修正（实验）")
            VSwitch {
                objectName: "nr-uiCorrection"
                checked: editor.layerData.uiCorrection
                onToggled: checked => editor.edited(editor.layerData.index,"uiCorrection",checked?1:0)
            }
        }
    }
    VSubGroup {
        objectName: "nr-residual-group"
        Layout.fillWidth: true
        label: qsTr("AI 细节力度微调"); count: editor.residualSpecs.length + (!editor.amdNr && !editor.residualStack ? 1 : 0)
        VRow {
            visible: !editor.amdNr && !editor.residualStack
            label: qsTr("HDR 高光保护")
            hint: qsTr("开启后，越亮的区域越接近原始亮度和颜色。仅影响 NVIDIA NR 的 HDR 画面。")
            VSwitch {
                objectName: "nr-hdr-highlight-protection"
                checked: editor.layerData.hdrHighlightProtection ?? false
                onToggled: checked => editor.edited(editor.layerData.index, "hdrHighlightProtection", checked ? 1 : 0)
            }
        }
        VRow {
            label: qsTr("调节方式")
            VSeg {
                objectName: "nr-residual-view"
                options: [{id:"web",label:qsTr("网状")},{id:"list",label:qsTr("列表")}]
                current: editor.residualWeb ? "web" : "list"
                onPicked: id => veyra.setPreference("nrResidualView", id)
            }
        }
        Repeater {
            model: editor.residualSpecs
            delegate: NrValueRow {
                required property var modelData
                visible: !editor.residualWeb || modelData.key === "total" || modelData.key === "stackStrength"
                spec: modelData; amount: editor.layerData[modelData.key]
                onEdited: amount => editor.edited(editor.layerData.index, modelData.key, amount)
            }
        }
        NrWebPad {
            id: residualPad
            objectName: "nr-residual-web"
            Layout.fillWidth: true
            visible: editor.residualWeb
            identity: String(editor.layerData.index) + ":" + editor.layerData.runtime + ":" + editor.residualStack
            axes: editor.residualSpecs.slice(1)
            values: editor.layerData
            onEdited: (key, value) => { if (residualPad.visible && residualPad.enabled) editor.edited(editor.layerData.index, key, value) }
        }
    }
    VSubGroup {
        objectName: "nr-correction-group"
        visible: !editor.residualStack
        Layout.fillWidth: true
        label: qsTr("画质防失真保护"); count: editor.layerData.correctionEnabled ? (editor.layerData.correctionAuto ? 1 : 9) : 0
        VRow {
            label: qsTr("开启防失真保护")
            hint: qsTr("防止 AI 改过头（人物偏色、天空过曝发白）；满意原效果可保持关闭")
            VSwitch {
                objectName: "nr-correctionEnabled"
                checked: editor.layerData.correctionEnabled ?? false
                onToggled: checked => editor.edited(editor.layerData.index,"correctionEnabled",checked?1:0)
            }
        }
        VRow {
            visible: editor.layerData.correctionEnabled ?? false
            label: qsTr("调控方式")
            VSeg {
                objectName: "nr-correctionAuto"
                options: [{id:"1",label:qsTr("自动")},{id:"0",label:qsTr("手动")}]
                current: (editor.layerData.correctionAuto ?? true) ? "1" : "0"
                onPicked: id => editor.edited(editor.layerData.index,"correctionAuto",Number(id))
            }
        }
        VRow {
            visible: (editor.layerData.correctionEnabled ?? false) && !(editor.layerData.correctionAuto ?? true)
            label: qsTr("调节方式")
            VSeg {
                objectName: "nr-correction-view"
                options: [{id:"web",label:qsTr("网状")},{id:"list",label:qsTr("列表")}]
                current: editor.correctionWeb ? "web" : "list"
                onPicked: id => veyra.setPreference("nrCorrectionView", id)
            }
        }
        NrWebPad {
            id: correctionPad
            objectName: "nr-correction-web"
            Layout.fillWidth: true
            visible: (editor.layerData.correctionEnabled ?? false) && !(editor.layerData.correctionAuto ?? true) && editor.correctionWeb
            identity: String(editor.layerData.index) + ":" + editor.layerData.runtime
            axes: editor.correctionSpecs
            values: editor.layerData
            onEdited: (key, value) => { if (correctionPad.visible && correctionPad.enabled) editor.edited(editor.layerData.index, key, value) }
        }
        Repeater {
            model: editor.correctionSpecs
            delegate: NrValueRow {
                required property var modelData
                visible: (editor.layerData.correctionEnabled ?? false) && !(editor.layerData.correctionAuto ?? true) &&
                         !editor.correctionWeb
                spec: modelData; amount: editor.layerData[modelData.key] ?? modelData.defaultValue
                onEdited: amount => editor.edited(editor.layerData.index,modelData.key,amount)
            }
        }
        NrValueRow {
            visible: (editor.layerData.correctionEnabled ?? false) && (editor.layerData.correctionAuto ?? true)
            spec: ({key:"correctionAmount",label:qsTr("自动调控力度"),hint:qsTr("0 保留原始变化；1 按当前风格完整纠偏"),min:0,max:1,defaultValue:1})
            amount: editor.layerData.correctionAmount ?? 1
            onEdited: amount => editor.edited(editor.layerData.index,"correctionAmount",amount)
        }
        VButton {
            objectName: "nr-use-auto-defaults"
            // German and other long labels must not set the group's minimum width.
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: (editor.layerData.correctionEnabled ?? false) && !(editor.layerData.correctionAuto ?? true)
            text: qsTr("采用当前风格的自动参数"); ghost: true
            onClicked: editor.edited(editor.layerData.index,"correctionUseAuto",1)
        }
        Text {
            Layout.fillWidth: true
            visible: editor.layerData.correctionEnabled ?? false
            text: qsTr("自动参数分别适配风格 0／1／2。手动可独立保留颜色、亮度和暗部；保护会降低对应变化量。时域稳定复用光流，切换方式保留手动数值。")
            color: Theme.t3; font.pixelSize: 11; wrapMode: Text.WordWrap
        }
    }
    VSubGroup {
        id: fineGroup
        objectName: "nr-fine-tune-group"
        Layout.fillWidth: true
        label: qsTr("画质微调")
        VRow {
            label: qsTr("开启此层微调")
            VSwitch {
                objectName: "nr-fine-tune-enabled"
                checked: editor.layerData.fineTune?.enabled ?? false
                onToggled: checked => editor.edited(editor.layerData.index, "fine.enabled", checked ? 1 : 0)
            }
        }
        Repeater {
            model: fineGroup.expanded && (editor.layerData.fineTune?.enabled ?? false) ? [
                {key:"maxBrighten",label:qsTr("最大亮化（档）"),hint:qsTr("设为 0 时不限制"),min:0,max:4,defaultValue:0},
                {key:"maxDarken",label:qsTr("最大暗化（档）"),hint:qsTr("设为 0 时不限制"),min:0,max:4,defaultValue:0},
                {key:"hue",label:qsTr("色相变化"),min:0,max:4,defaultValue:1},
                {key:"maxChroma",label:qsTr("色度变化上限"),hint:qsTr("设为 0 时不限制"),min:0,max:2,defaultValue:0},
                {key:"shadows",label:qsTr("阴影变化"),min:0,max:4,defaultValue:1},
                {key:"midtones",label:qsTr("中间调变化"),min:0,max:4,defaultValue:1},
                {key:"highlights",label:qsTr("高光变化"),min:0,max:4,defaultValue:1},
                {key:"tone",label:qsTr("低频明暗变化"),min:0,max:4,defaultValue:1},
                {key:"texture",label:qsTr("纹理变化"),min:0,max:4,defaultValue:1},
                {key:"clarity",label:qsTr("局部对比变化"),min:0,max:4,defaultValue:1},
                {key:"radius",label:qsTr("局部观察半径"),min:1,max:4,defaultValue:2},
                {key:"darkHalo",label:qsTr("暗色光晕抑制"),min:0,max:1,defaultValue:0},
                {key:"brightHalo",label:qsTr("亮色光晕抑制"),min:0,max:1,defaultValue:0}
            ] : []
            delegate: NrValueRow {
                required property var modelData
                spec: modelData
                amount: editor.layerData.fineTune?.[modelData.key] ?? modelData.defaultValue
                onEdited: amount => editor.edited(editor.layerData.index, "fine." + modelData.key, amount)
            }
        }
        VButton {
            visible: editor.layerData.fineTune?.enabled ?? false
            text: qsTr("恢复默认"); ghost: true
            onClicked: editor.edited(editor.layerData.index, "fine.reset", 1)
        }
    }
    VSubGroup {
        id: labGroup
        objectName: "nr-model-lab-group"
        Layout.fillWidth: true
        visible: (editor.layerData.labModel ?? 0) > 0
        label: qsTr("神经引擎调谐 · 模型 %1").arg(editor.layerData.labModel === 1 ? "A" : "B")
        count: 12
        Loader {
            active: labGroup.expanded && labGroup.visible
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            sourceComponent: ColumnLayout {
                id: labPage
                spacing: 6
                readonly property int index: editor.layerData.index
                readonly property int model: editor.layerData.labModel ?? 0
                property string status: ""
                property var axisMap: ({})
                readonly property var controlMeta: ({
                    semantic:        { label: qsTr("全局语义重塑"), hint: qsTr("驱动全局理解与材质重构力度") },
                    tension:         { label: qsTr("特征张力强度"), hint: qsTr("增强非线性细节与层次冲击力") },
                    sourceAnchor:    { label: qsTr("源画锚定比例"), hint: qsTr("越高越贴近原游戏纹理") },
                    baseLighting:    { label: qsTr("底层光影深度"), hint: qsTr("调节基础明暗与环境光氛围") },
                    rgbGain:         { label: qsTr("色彩输出增益"), hint: qsTr("控制解码输出的色彩与反差力度") },
                    chromaBias:      { label: qsTr("色彩倾向偏移"), hint: qsTr("正向鲜活，负向克制") },
                    lumaBias:        { label: qsTr("明暗倾向偏移"), hint: qsTr("正向提亮，负向压深影调") },
                    toneStyleBias:   { label: qsTr("影调风格偏移"), hint: qsTr("偏移网络内部对比曲线") },
                    detailPass:      { label: qsTr("多尺度纹理贯通"), hint: qsTr("控制原图精细结构透传比例") },
                    temporalInertia: { label: qsTr("时域历史惯性"), hint: qsTr("提高更稳抗闪，降低响应更利落") },
                    grainFloor:      { label: qsTr("神经噪点容忍度"), hint: qsTr("权衡降噪平滑与颗粒保留") },
                    edgeMaskWeight:  { label: qsTr("边缘与遮罩权重"), hint: qsTr("调节边缘与人像遮罩敏感度") }
                })
                // Row layout only; each row reads its value from axisMap. Rebuilding
                // the rows on every refresh (each live preview commit refreshes)
                // released the slider being dragged after its first update.
                readonly property var curatedRows: {
                    const maps = Neural.coreControlMaps(model)
                    const out = []
                    for (let i = 0; i < maps.length; ++i) {
                        const c = maps[i]
                        const m = controlMeta[c.key] || { label: c.key, hint: "" }
                        out.push({
                            id: c.primaryId,
                            key: c.key,
                            spec: c,
                            label: m.label,
                            hint: m.hint,
                            minimum: c.min,
                            maximum: c.max,
                            neutral: c.neutral
                        })
                    }
                    return out
                }
                function refresh() {
                    const axes = veyra.nrModelLabAxes(index, model)
                    axisMap = Neural.indexAxes(axes)
                    status = veyra.nrModelLabStatus(model)
                }
                Component.onCompleted: refresh()
                onIndexChanged: refresh()
                onModelChanged: refresh()
                Connections {
                    target: veyra
                    function onNrLayersChanged() { labPage.refresh() }
                    function onSnapshotChanged() { labPage.status = veyra.nrModelLabStatus(labPage.model) }
                    function onNrLabPreviewChanged() { labPage.status = veyra.nrModelLabStatus(labPage.model) }
                }
                VRow {
                    label: qsTr("启用神经引擎调谐")
                    hint: qsTr("同型号 NR 层共享，松开滑块后应用；五段深度均衡器请在独立工作台调节。")
                    VSwitch {
                        objectName: "nr-lab-enabled"
                        checked: editor.layerData.labEnabled ?? false
                        onToggled: checked => veyra.setNrModelLabEnabled(labPage.index, labPage.model, checked)
                    }
                }
                VButton {
                    Layout.fillWidth: true
                    ghost: true
                    iconName: "cpu"
                    text: qsTr("在独立工作台打开五段神经深度均衡器 →")
                    onClicked: editor.openTuningRequested(labPage.index, "neural")
                }
                Text {
                    objectName: "nr-lab-status"
                    Layout.fillWidth: true
                    text: labPage.status
                    color: Theme.t2; font.family: Theme.fontUi; font.pixelSize: 11
                    wrapMode: Text.WordWrap
                }
                DialogTextField {
                    id: axisSearch
                    objectName: "nr-lab-search"
                    Layout.fillWidth: true
                    placeholder: qsTr("筛选核心调谐项")
                }
                ListView {
                    id: axisList
                    objectName: "nr-lab-axes"
                    Layout.fillWidth: true
                    Layout.preferredHeight: count > 0 ? Math.min(280, Math.max(Theme.rowMinHeight, contentHeight)) : 0
                    clip: true
                    reuseItems: true
                    model: {
                        const query = axisSearch.text.trim().toLowerCase()
                        return labPage.curatedRows.filter(item => query.length === 0
                            || String(item.id).includes(query)
                            || item.label.toLowerCase().includes(query)
                            || item.key.toLowerCase().includes(query))
                    }
                    delegate: NrValueRow {
                        required property var modelData
                        width: axisList.width
                        spec: ({key: "lab-" + modelData.id, label: modelData.label, hint: modelData.hint,
                            min: modelData.minimum, max: modelData.maximum, defaultValue: modelData.neutral})
                        amount: Neural.readControlValue(modelData.spec, labPage.axisMap)
                        live: true
                        liveInterval: 110
                        decimals: 2
                        onEdited: amount => {
                            const edits = Neural.buildControlEdits(modelData.spec, amount)
                            if (edits.length === 1 && !dragging) veyra.setNrModelLabAxis(labPage.index, labPage.model, edits[0].id, edits[0].value)
                            else if (edits.length > 0) veyra.setNrModelLabAxesBatch(labPage.index, labPage.model, edits, dragging)
                        }
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 6
                    VButton {
                        text: qsTr("撤销"); ghost: true
                        enabled: editor.layerData.labCanUndo ?? false
                        onClicked: veyra.undoNrModelLab(labPage.index, labPage.model)
                    }
                    VButton {
                        text: qsTr("全部归零"); ghost: true
                        onClicked: veyra.resetNrModelLab(labPage.index, labPage.model, -1)
                    }
                    VButton {
                        text: qsTr("复制方案"); ghost: true
                        onClicked: veyra.copyNrModelLabRecipe(labPage.index, labPage.model)
                    }
                    VButton {
                        text: qsTr("粘贴方案"); ghost: true
                        onClicked: veyra.pasteNrModelLabRecipe(labPage.index, labPage.model, 0)
                    }
                }
            }
        }
    }
    VSubGroup {
        objectName: "nr-experimental-group"
        visible: !editor.residualStack
        Layout.fillWidth: true
        label: qsTr("实验"); count: editor.layerData.temporal ? 3 : 2
        VRow {
            label: qsTr("防画面闪烁")
            hint: editor.layerData.correctionEnabled ? qsTr("防失真保护已自动接管时域抗闪") : qsTr("减轻树叶、栅栏、文字的细微抖动（需光流）")
            VSwitch {
                objectName: "nr-temporal"
                checked: editor.layerData.temporal
                enabled: !(editor.layerData.correctionEnabled ?? false)
                onToggled: checked => editor.edited(editor.layerData.index,"temporal",checked?1:0)
            }
        }
        VRow {
            objectName: "nr-antiflicker-row"
            // Only meaningful when temporal accumulation is on; the tier picks
            // how the accumulation behaves, not whether it runs.
            visible: editor.layerData.temporal
            label: qsTr("防闪烁模式")
            hint: (editor.layerData.correctionEnabled ?? false) ? qsTr("画面调控已接管时域稳定；关闭调控后恢复此设置")
                                                               : qsTr("智能跟随通用，文字/静态选静止优先，怕变糊选保留纹理")
            VSelect {
                objectName: "nr-antiflicker"
                enabled: !(editor.layerData.correctionEnabled ?? false)
                options: [
                    {id:"1",label:qsTr("静止优先（文字更稳）")},
                    {id:"2",label:qsTr("智能跟随（默认）")},
                    {id:"3",label:qsTr("智能增强（抗闪更强）")},
                    {id:"4",label:qsTr("保留纹理（不易变糊）")}
                ]
                value: options.find(o => Number(o.id) === editor.layerData.antiFlicker)?.label ?? qsTr("智能跟随（默认）")
                onPicked: id => editor.edited(editor.layerData.index,"antiFlicker",Number(id))
            }
        }
        VRow {
            visible: editor.listControls
            label: qsTr("先画质增强再放大（更省显卡）")
            hint: qsTr("把 NR 移到超分前处理（更低延迟、明显省显卡），动作游戏或 4K 吃紧时推荐开；看电影追求极致细节可关")
            VSwitch {
                checked: editor.nrFirst
                onToggled: checked => editor.orderEdited(checked)
            }
        }
    }
}
