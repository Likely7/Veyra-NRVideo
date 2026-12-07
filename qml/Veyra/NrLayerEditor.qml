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
    readonly property var inferenceResidualSpecs: [{key:"total",label:qsTr("Overall Enhancement Strength"),hint:qsTr("Master multiplier; adjust if AI enhancement feels too strong or too subtle (default 1.00)"),min:0,max:5,defaultValue:1},
               {key:"darken",label:qsTr("Shadow Depth"),hint:qsTr("Controls how much AI deepens shadows; lower it if dark scenes look too black"),min:0,max:3.5,defaultValue:1},
               {key:"brighten",label:qsTr("Highlight Boost"),hint:qsTr("Controls how much AI brightens highlights and details; 0 disables brightening"),min:0,max:3.5,defaultValue:1},
               {key:"color",label:qsTr("Color Vibrance"),hint:qsTr("Controls how much color saturation AI adds; lower it if colors look oversaturated or shifted"),min:0,max:3.5,defaultValue:1},
               {key:"luminance",label:qsTr("Contrast Depth"),hint:qsTr("Controls how much AI boosts contrast depth; 0 keeps original tonal range"),min:0,max:3.5,defaultValue:1}]
    readonly property var residualSpecs: residualStack ? [
        {key:"stackStrength",label:qsTr("Stack strength"),hint:qsTr("0 bypasses this layer, 1 applies the full effect"),min:0,max:1,defaultValue:1},
        ...inferenceResidualSpecs.slice(1,4),
        {key:"stackLimit",label:qsTr("Change limit"),hint:qsTr("Reduces excessive brightness and color changes"),min:0,max:1,defaultValue:0},
        {key:"stackDetail",label:qsTr("Detail emphasis"),hint:qsTr("Favors changes to edges and textures"),min:0,max:1,defaultValue:0}
    ] : inferenceResidualSpecs
    readonly property var correctionSpecs: [{key:"hueProtection",label:qsTr("Anti-Color-Shift (Hue Guard)"),hint:qsTr("Prevents skin tones or objects from shifting yellow/red; keeps original hue"),min:0,max:1,defaultValue:1},
                    {key:"chromaProtection",label:qsTr("Anti-Oversaturation (Chroma Guard)"),hint:qsTr("Caps excessive saturation boosts while keeping subtle, natural vibrance"),min:0,max:1,defaultValue:0.75},
                    {key:"neutralProtection",label:qsTr("Neutral White Guard"),hint:qsTr("Prevents white walls, clouds, and gray areas from picking up AI color tint"),min:0,max:1,defaultValue:0},
                    {key:"colorRetention",label:qsTr("Source color retention"),hint:qsTr("Preserves original hue and saturation; 1.00 keeps source colors untouched"),min:0,max:1,defaultValue:0},
                    {key:"luminanceRetention",label:qsTr("Preserve Source Brightness"),hint:qsTr("Limits AI brightness shifts; 1.00 keeps original luminance unchanged"),min:0,max:1,defaultValue:0},
                    {key:"shadowProtection",label:qsTr("Shadow Detail Guard"),hint:qsTr("Prevents shadows from crushing too dark and keeps shadow detail"),min:0,max:1,defaultValue:0},
                    {key:"highlightProtection",label:qsTr("Anti-Clipping (Highlight Guard)"),hint:qsTr("Prevents skies and lights from blowing out white; keeps highlight gradation"),min:0,max:1,defaultValue:1},
                    {key:"localCompression",label:qsTr("Local Contrast Smoothing"),hint:qsTr("Softens harsh local brightness and color spikes together"),min:0,max:1,defaultValue:0.75},
                    {key:"temporalStability",label:qsTr("Temporal Anti-Flicker"),hint:qsTr("Reduces subtle flicker during playback; not visible on paused still frames"),min:0,max:1,defaultValue:0.8}]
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
        return choice ? choice.label : qsTr("RX 7000 / 9000 · AMD NR (experimental)")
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
        {id:"0",label:qsTr("1080p · default")}, {id:"5",label:"1440p",disabled:amdNr,note:amdNr ? qsTr("AMD NR has a maximum 1080p pixel budget") : ""}, {id:"1",label:qsTr("Native"),disabled:amdNr,note:amdNr ? qsTr("AMD NR has a maximum 1080p pixel budget") : ""},
        {id:"6",label:qsTr("Auto (by load)"),disabled:autoReason.length>0,note:autoReason},
        {id:"manual",label:qsTr("Manual")}
    ]
    readonly property string sizeLabel: manualSize ? qsTr("Manual") : sizeChoices.find(o => Number(o.id) === layerData.sizePolicy)?.label ?? qsTr("Unknown")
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
            text: qsTr("Copy this layer"); enabled: editor.layerCount < 4
            onClicked: editor.duplicateRequested(editor.layerData.index)
        }
        VButton {
            objectName: "nr-reset"
            text: qsTr("Reset to default"); ghost: true
            onClicked: if (editor.enabled) editor.resetRequested(editor.layerData.index)
        }
        VButton {
            objectName: "nr-remove"
            text: qsTr("Delete this layer")
            onClicked: editor.removeRequested(editor.layerData.index)
        }
    }
    VRow {
        visible: editor.residualStack || (editor.layerData.stackAvailable ?? false)
        label: qsTr("Low-cost residual layer")
        hint: editor.residualStack && !(editor.layerData.stackHasBase ?? false)
              ? qsTr("Bypassed. Place this layer after an inference layer in the same NR segment.")
              : qsTr("Reuses the changes from the current NR segment and skips this layer’s model inference")
        VSwitch {
            objectName: "nr-residual-stack"
            checked: editor.residualStack
            onToggled: checked => editor.edited(editor.layerData.index, "residualStack", checked ? 1 : 0)
        }
    }
    VRow {
        visible: !editor.residualStack
        label: qsTr("NR version")
        hint: qsTr("Shared by the whole chain · switching rebuilds the NR pipeline")
        VSelect {
            objectName: "nr-runtime"
            value: editor.layerData.runtime === 4 ? editor.amdRuntimeLabel
                   : editor.layerData.runtime === 3 ? qsTr("RTX 50 · NVIDIA original")
                   : "RTX 20–50 · SF 310.9.16"
            options: veyra.nrRuntimeChoices || [{id:"2",label:"RTX 20–50 · SF 310.9.16"},{id:"3",label:qsTr("RTX 50 · NVIDIA original")},{id:"4",label:qsTr("RX 7000 / 9000 · AMD NR (experimental)")}]
            onPicked: id => editor.edited(editor.layerData.index, "runtime", Number(id))
        }
    }
    VRow {
        objectName: "nr-performance-row"
        visible: !editor.residualStack
        label: qsTr("Performance Model (Lighter GPU)")
        hint: editor.amdNr ? qsTr("On uses the lightweight Small model for lower GPU load and steadier FPS; off uses the original full model.")
                           : qsTr("Uses a lighter AI model (~25–40% faster NR). Recommended for 4K or mid-range GPUs; turn off on high-end GPUs for maximum texture detail.")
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
        label: qsTr("NR motion source")
        enabled: Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        hint: qsTr("Shared by the whole chain; anti-flicker still needs optical flow when on")
        VSeg {
            objectName: "nr-motion-source"
            options: [{id:"0",label:qsTr("Zero motion")},{id:"1",label:qsTr("Optical flow")}]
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
        label: qsTr("NVIDIA optical flow grid")
        hint: qsTr("Shared across the chain · Changing this rebuilds optical flow resources")
        value: veyra.activeNvidiaFlowGrid > 0
               ? qsTr("Active grid %1×%2").arg(veyra.activeNvidiaFlowGrid).arg(veyra.activeNvidiaFlowGrid) : ""
        VSeg {
            objectName: "nr-nvidia-flow-grid"
            options: [{id:"4",label:"4×4"},{id:"2",label:"2×2"},{id:"1",label:"1×1"}]
            current: String(veyra.nvidiaFlowGrid)
            onPicked: id => { if (editor.enabled) veyra.nvidiaFlowGrid = Number(id) }
        }
    }
    VRow {
        visible: !editor.residualStack
        label: qsTr("Internal processing resolution")
        enabled: Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        hint: qsTr("Internal downsampling · output size unchanged")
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
        label: qsTr("Processing scale")
        hint: qsTr("Apply on release · scale both dimensions")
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
        text: editor.amdNr ? qsTr("Manual scale is relative to the input within the 1080p budget. It applies to preview and video export; the output size is unchanged.")
                          : qsTr("Manual scale changes the width and height of this layer’s input; 50% is about one quarter of the pixels. It applies to preview and video export; the output size is unchanged.")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
    Text {
        Layout.fillWidth: true
        visible: !editor.residualStack && editor.layerData.sizePolicy === 6
        text: qsTr("Auto adjusts preview processing from 100% to 40% using enhancement time. Prebuilt instances add about 1.7GB of VRAM and half a second of startup time. Video export uses a fixed maximum of 1440p; the output size is unchanged.") +
              (veyra.nrAutoStatus.length > 0 ? "\n" + veyra.nrAutoStatus : "")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
    Text {
        Layout.fillWidth: true
        visible: !editor.residualStack
        text: editor.amdNr ? qsTr("AMD NR preview and video export use up to internal 1080p processing while keeping the video output size. Image export must still fit the model size budget.")
                          : qsTr("Preview and video export both process NR at the selected internal resolution, keeping the aspect ratio without upscaling small inputs; the output size is unchanged. Image export is still fully processed.")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
    Text {
        Layout.fillWidth: true
        visible: !editor.residualStack && !editor.amdNr && editor.layerCount > 1 &&
                 (!editor.listControls || (veyra.nrLayers.length > 0 && editor.layerData.index === veyra.nrLayers[0].index))
        text: qsTr("For multiple NR layers, try 720p first and 1080p last; for three layers, try 480p / 720p / 1080p. Lowering the earlier layers changes the image. Video export also uses each layer's selected resolution.")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
    VButton {
        objectName: "nr-open-tuning-window"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        primary: true
        iconName: "sparkles"
        text: qsTr("Open Standalone NR Tuning Studio (Recommended)")
        onClicked: editor.openTuningRequested(editor.layerData.index, "core")
    }
    NrValueRow {
        visible: !editor.residualStack
        spec: ({key:"intensity",label:qsTr("Model strength"),min:0,max:1})
        enabled: Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        amount: editor.layerData.intensity
        onEdited: amount => editor.edited(editor.layerData.index, "intensity", amount)
    }
    Text {
        Layout.fillWidth: true
        visible: !editor.residualStack && (editor.amdNr || !Support.available(veyra, "nr" + editor.layerData.runtime))
        text: !Support.available(veyra, "nr" + editor.layerData.runtime) ? Support.reason(veyra, "nr" + editor.layerData.runtime) : qsTr("AMD AI Enhancement (experimental): for RX 7000 / 9000 (requires a recent HIP driver). Performance mode uses the lightweight Small model, off uses the original model; up to 1080p internal pixel budget with native HDR base preservation.")
        color: Theme.t3; font.pixelSize: 11; wrapMode: Text.WordWrap
    }
    VSubGroup {
        objectName: "nr-model-group"
        visible: !editor.residualStack
        enabled: !editor.amdNr && Support.available(veyra, "nr" + editor.layerData.runtime)
        opacity: enabled ? 1 : 0.4
        Layout.fillWidth: true
        label: qsTr("Model parameters"); count: 6
        Repeater {
            model: [{key:"tone",label:qsTr("Local tone"),min:0,max:1},
                    {key:"structure",label:qsTr("Local structure"),min:0,max:1}]
            delegate: NrValueRow {
                required property var modelData
                spec: modelData; amount: editor.layerData[modelData.key]
                onEdited: amount => editor.edited(editor.layerData.index, modelData.key, amount)
            }
        }
        VRow {
            label: qsTr("Portrait Skin Refinement")
            hint: editor.layerData.skin >= 0 ? qsTr("Smart Mask linked automatically · live") : qsTr("Handled automatically by the model when off")
            VSelect {
                objectName: "nr-skin-mode"
                value: editor.layerData.skin < 0 ? qsTr("Auto") : qsTr("Custom")
                options: [{id:"-1",label:qsTr("Auto")},{id:"1",label:qsTr("Custom")}]
                onPicked: id => editor.edited(editor.layerData.index,"skin",Number(id))
            }
        }
        NrValueRow {
            visible: editor.layerData.skin >= 0
            spec: ({key:"skin",label:qsTr("Skin Texture Strength"),min:0,max:2,defaultValue:1})
            amount: Math.max(0,editor.layerData.skin)
            onEdited: amount => editor.edited(editor.layerData.index,"skin",amount)
        }
        VRow {
            label: qsTr("Picture Style (Experimental)")
            VSeg {
                objectName: "nr-style"
                options: [{id:"0",label:"0"},{id:"1",label:"1"},{id:"2",label:"2"}]
                current: String(editor.layerData.style)
                onPicked: id => editor.edited(editor.layerData.index,"style",Number(id))
            }
        }
        VRow {
            label: qsTr("Auto Mask (Experimental)")
            VSwitch {
                objectName: "nr-autoMask"
                checked: editor.layerData.autoMask
                onToggled: checked => editor.edited(editor.layerData.index,"autoMask",checked?1:0)
            }
        }
        VRow {
            label: qsTr("UI Text Correction (Experimental)")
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
        label: qsTr("AI Detail Balance"); count: editor.residualSpecs.length + (!editor.amdNr && !editor.residualStack ? 1 : 0)
        VRow {
            visible: !editor.amdNr && !editor.residualStack
            label: qsTr("HDR highlight protection")
            hint: qsTr("When on, the brightest areas stay closer to their original brightness and colour. Affects only NVIDIA NR on HDR pictures.")
            VSwitch {
                objectName: "nr-hdr-highlight-protection"
                checked: editor.layerData.hdrHighlightProtection ?? false
                onToggled: checked => editor.edited(editor.layerData.index, "hdrHighlightProtection", checked ? 1 : 0)
            }
        }
        VRow {
            label: qsTr("Adjustment method")
            VSeg {
                objectName: "nr-residual-view"
                options: [{id:"web",label:qsTr("Web")},{id:"list",label:qsTr("List")}]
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
        label: qsTr("Artifact & Color Protection"); count: editor.layerData.correctionEnabled ? (editor.layerData.correctionAuto ? 1 : 9) : 0
        VRow {
            label: qsTr("Enable Artifact Protection")
            hint: qsTr("Prevents AI over-processing (shifted skin tones, blown-out skies); leave off if you already like the look")
            VSwitch {
                objectName: "nr-correctionEnabled"
                checked: editor.layerData.correctionEnabled ?? false
                onToggled: checked => editor.edited(editor.layerData.index,"correctionEnabled",checked?1:0)
            }
        }
        VRow {
            visible: editor.layerData.correctionEnabled ?? false
            label: qsTr("Correction mode")
            VSeg {
                objectName: "nr-correctionAuto"
                options: [{id:"1",label:qsTr("Auto")},{id:"0",label:qsTr("Manual")}]
                current: (editor.layerData.correctionAuto ?? true) ? "1" : "0"
                onPicked: id => editor.edited(editor.layerData.index,"correctionAuto",Number(id))
            }
        }
        VRow {
            visible: (editor.layerData.correctionEnabled ?? false) && !(editor.layerData.correctionAuto ?? true)
            label: qsTr("Adjustment method")
            VSeg {
                objectName: "nr-correction-view"
                options: [{id:"web",label:qsTr("Web")},{id:"list",label:qsTr("List")}]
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
            spec: ({key:"correctionAmount",label:qsTr("Automatic control amount"),hint:qsTr("0 retains raw changes; 1 applies this style’s full correction"),min:0,max:1,defaultValue:1})
            amount: editor.layerData.correctionAmount ?? 1
            onEdited: amount => editor.edited(editor.layerData.index,"correctionAmount",amount)
        }
        VButton {
            objectName: "nr-use-auto-defaults"
            // German and other long labels must not set the group's minimum width.
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: (editor.layerData.correctionEnabled ?? false) && !(editor.layerData.correctionAuto ?? true)
            text: qsTr("Use this style’s automatic values"); ghost: true
            onClicked: editor.edited(editor.layerData.index,"correctionUseAuto",1)
        }
        Text {
            Layout.fillWidth: true
            visible: editor.layerData.correctionEnabled ?? false
            text: qsTr("Automatic values are tuned for styles 0/1/2. Manual controls independently retain color, lightness and shadows, reducing the corresponding changes. Temporal stability uses optical flow; switching modes preserves manual values.")
            color: Theme.t3; font.pixelSize: 11; wrapMode: Text.WordWrap
        }
    }
    VSubGroup {
        id: fineGroup
        objectName: "nr-fine-tune-group"
        Layout.fillWidth: true
        label: qsTr("Picture fine-tuning")
        VRow {
            label: qsTr("Enable fine-tuning for this layer")
            VSwitch {
                objectName: "nr-fine-tune-enabled"
                checked: editor.layerData.fineTune?.enabled ?? false
                onToggled: checked => editor.edited(editor.layerData.index, "fine.enabled", checked ? 1 : 0)
            }
        }
        Repeater {
            model: fineGroup.expanded && (editor.layerData.fineTune?.enabled ?? false) ? [
                {key:"maxBrighten",label:qsTr("Max brightening (stops)"),hint:qsTr("Set to 0 for no limit"),min:0,max:4,defaultValue:0},
                {key:"maxDarken",label:qsTr("Max darkening (stops)"),hint:qsTr("Set to 0 for no limit"),min:0,max:4,defaultValue:0},
                {key:"hue",label:qsTr("Hue change"),min:0,max:4,defaultValue:1},
                {key:"maxChroma",label:qsTr("Chroma change limit"),hint:qsTr("Set to 0 for no limit"),min:0,max:2,defaultValue:0},
                {key:"shadows",label:qsTr("Shadow change"),min:0,max:4,defaultValue:1},
                {key:"midtones",label:qsTr("Midtone change"),min:0,max:4,defaultValue:1},
                {key:"highlights",label:qsTr("Highlight change"),min:0,max:4,defaultValue:1},
                {key:"tone",label:qsTr("Low-frequency luminance change"),min:0,max:4,defaultValue:1},
                {key:"texture",label:qsTr("Texture change"),min:0,max:4,defaultValue:1},
                {key:"clarity",label:qsTr("Local contrast change"),min:0,max:4,defaultValue:1},
                {key:"radius",label:qsTr("Local sampling radius"),min:1,max:4,defaultValue:2},
                {key:"darkHalo",label:qsTr("Dark halo suppression"),min:0,max:1,defaultValue:0},
                {key:"brightHalo",label:qsTr("Bright halo suppression"),min:0,max:1,defaultValue:0}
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
            text: qsTr("Reset to default"); ghost: true
            onClicked: editor.edited(editor.layerData.index, "fine.reset", 1)
        }
    }
    VSubGroup {
        id: labGroup
        objectName: "nr-model-lab-group"
        Layout.fillWidth: true
        visible: (editor.layerData.labModel ?? 0) > 0
        label: qsTr("Neural Sculpting · Model %1").arg(editor.layerData.labModel === 1 ? "A" : "B")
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
                    semantic:        { label: qsTr("Global Semantic Weight"), hint: qsTr("Drives global scene understanding and material synthesis") },
                    tension:         { label: qsTr("Feature Tension"), hint: qsTr("Boosts nonlinear detail and depth punch") },
                    sourceAnchor:    { label: qsTr("Source Anchor Blend"), hint: qsTr("Higher stays closer to original game texture") },
                    baseLighting:    { label: qsTr("Base Lighting Depth"), hint: qsTr("Adjusts base lighting and ambient atmosphere") },
                    rgbGain:         { label: qsTr("RGB Output Gain"), hint: qsTr("Controls decoder output color and contrast punch") },
                    chromaBias:      { label: qsTr("Chroma Direction Bias"), hint: qsTr("Positive: vivid; negative: restrained") },
                    lumaBias:        { label: qsTr("Luma Direction Bias"), hint: qsTr("Positive lifts brightness; negative deepens shadows") },
                    toneStyleBias:   { label: qsTr("Tone & Style Bias"), hint: qsTr("Shifts internal network contrast curve") },
                    detailPass:      { label: qsTr("Multi-Scale Detail Pass"), hint: qsTr("Controls how much original fine structure passes through") },
                    temporalInertia: { label: qsTr("Temporal History Inertia"), hint: qsTr("Higher for steadier anti-flicker; lower for crisper motion") },
                    grainFloor:      { label: qsTr("Neural Grain Floor"), hint: qsTr("Balances denoise smoothness vs grain retention") },
                    edgeMaskWeight:  { label: qsTr("Edge & Mask Weight"), hint: qsTr("Adjusts edge and portrait mask sensitivity") }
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
                    label: qsTr("Enable Neural Engine Sculpting")
                    hint: qsTr("Shared across NR layers of the same model and applied on release; open the Tuning Studio for the 5-Band Depth EQ.")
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
                    text: qsTr("Open 5-Band Neural Depth EQ in Studio →")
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
                    placeholder: qsTr("Filter core tuning controls")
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
                        text: qsTr("Undo"); ghost: true
                        enabled: editor.layerData.labCanUndo ?? false
                        onClicked: veyra.undoNrModelLab(labPage.index, labPage.model)
                    }
                    VButton {
                        text: qsTr("Reset All"); ghost: true
                        onClicked: veyra.resetNrModelLab(labPage.index, labPage.model, -1)
                    }
                    VButton {
                        text: qsTr("Copy Profile"); ghost: true
                        onClicked: veyra.copyNrModelLabRecipe(labPage.index, labPage.model)
                    }
                    VButton {
                        text: qsTr("Paste Profile"); ghost: true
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
        label: qsTr("Experimental"); count: editor.layerData.temporal ? 3 : 2
        VRow {
            label: qsTr("Anti-Flicker")
            hint: editor.layerData.correctionEnabled ? qsTr("Artifact protection automatically manages temporal anti-flicker") : qsTr("Reduces fine shimmer on foliage, fences, and text (requires optical flow)")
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
            label: qsTr("Anti-Flicker Mode")
            hint: (editor.layerData.correctionEnabled ?? false) ? qsTr("Image correction controls temporal stability; this setting returns when correction is off")
                                                               : qsTr("Smart Follow fits most content; pick Static First for text/UI or Preserve Texture to avoid softening")
            VSelect {
                objectName: "nr-antiflicker"
                enabled: !(editor.layerData.correctionEnabled ?? false)
                options: [
                    {id:"1",label:qsTr("Static First (Steadier Text)")},
                    {id:"2",label:qsTr("Smart Follow (Default)")},
                    {id:"3",label:qsTr("Smart Boost (Stronger Anti-Flicker)")},
                    {id:"4",label:qsTr("Preserve Texture (Less Blur)")}
                ]
                value: options.find(o => Number(o.id) === editor.layerData.antiFlicker)?.label ?? qsTr("Smart Follow (Default)")
                onPicked: id => editor.edited(editor.layerData.index,"antiFlicker",Number(id))
            }
        }
        VRow {
            visible: editor.listControls
            label: qsTr("Enhance Before Upscale (Lighter GPU)")
            hint: qsTr("Runs NR before SR (lower latency and much lighter GPU load). Recommended for action games or tight 4K budgets; turn off for maximum movie detail.")
            VSwitch {
                checked: editor.nrFirst
                onToggled: checked => editor.orderEdited(checked)
            }
        }
    }
}
