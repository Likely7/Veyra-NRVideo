import QtQuick
import QtQuick.Layouts
import "EffectSupport.js" as Support

ColumnLayout {
    id: editor
    property string namePrefix: "list"
    spacing: 6
    // Tiers and the supersample shrink belong to the RTX Video SR families
    // (standard / high bitrate / streaming); double SR takes every SR algorithm.
    readonly property bool srAvailable: Support.available(veyra,"sr")
    readonly property string algorithm: veyra.srAlgorithmOf(veyra.videoSrQuality)
    readonly property string secondAlgorithm: veyra.srAlgorithmOf(veyra.dualSrQuality)
    readonly property bool deblur: algorithm === "rtx-db"
    readonly property bool dualSrActive: !deblur && veyra.dualSrEnabled && secondAlgorithm !== "rtx-db"
    readonly property bool supported: algorithm.startsWith("rtx") && srAvailable
    readonly property bool secondRtx: dualSrActive && secondAlgorithm.startsWith("rtx")
    readonly property bool finalFsr: (dualSrActive ? secondAlgorithm : algorithm) === "5"
    readonly property bool usesNis: veyra.videoSrQuality === 24 || (dualSrActive && veyra.dualSrQuality === 24)
    readonly property bool smartSrSupported: algorithm === "rtx" && srAvailable
    readonly property bool manual: veyra.srPrescale >= 150 && veyra.srPrescale <= 190
    readonly property var targets: [{id:"1",label:"2K"},{id:"2",label:"4K"},{id:"4",label:"5K"},{id:"5",label:"6K"},{id:"6",label:"7K"},{id:"3",label:"8K"}]
    // SR-3: Explicit notice when SR is on for a 4K source with no enlargement,
    // with one-click Smart SR and 1:1 AI Deblur actions.
    Rectangle {
        objectName: editor.namePrefix + "-sr-unscaled-4k-banner"
        visible: veyra.srUnscaled4kNotice === true
        Layout.fillWidth: true
        implicitHeight: noticeCol.implicitHeight + 16
        radius: Theme.rCtl
        color: Theme.warnGlow
        border.width: 1
        border.color: Theme.warn
        ColumnLayout {
            id: noticeCol
            anchors.fill: parent
            anchors.margins: 8
            spacing: 6
            Text {
                text: qsTr("Source is already 4K — no upscaling applied")
                color: Theme.warn
                font.family: Theme.fontUi
                font.pixelSize: 12
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Text {
                text: qsTr("Console 4K output is often upscaled from 1080p/1440p—enable Smart SR in one click to descale and re-upscale cleanly, switch to 1:1 AI Deblur for same-resolution sharpening, or raise target size to 5K–8K.")
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: 11
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                VButton {
                    objectName: editor.namePrefix + "-sr-oneclick-smart"
                    visible: Support.available(veyra, "sr2")
                    primary: true
                    fontSize: 11
                    text: qsTr("Enable Smart SR")
                    onClicked: veyra.enableSmartSrOneClick()
                }
                VButton {
                    objectName: editor.namePrefix + "-sr-oneclick-deblur"
                    visible: Support.available(veyra, "sr13")
                    fontSize: 11
                    text: qsTr("Switch to 1:1 AI Deblur")
                    onClicked: veyra.enableDeblurSrOneClick()
                }
            }
        }
    }
    VRow {
        visible: !editor.deblur
        label: qsTr("Target size")
        hint: qsTr("Base SR size; with a shrink set, this is the intermediate size.")
        VSeg {
            objectName: editor.namePrefix+"-sr-target"
            // G2a: "Follow the monitor" picks the size of the monitor the window is on (option; default off).
            options: [{id:"display",label:qsTr("Follow the display")}].concat(editor.targets)
            current: veyra.srTargetFollowDisplay ? "display" : String(veyra.srTargetIndex)
            onPicked: id => {
                if (id === "display") { veyra.srTargetFollowDisplay = true; return }
                veyra.srTargetFollowDisplay = false
                veyra.srTargetIndex = Number(id)
            }
        }
    }
    VRow {
        visible: !editor.supported
        label: qsTr("Super resolution motion source")
        hint: qsTr("Motion reference for DLSS / FSR / XeSS temporal upscaling")
        VSeg { options:[{id:"0",label:qsTr("Zero motion")},{id:"1",label:qsTr("Optical flow")}]; current:String(veyra.srMotionSource); onPicked:id=>veyra.srMotionSource=Number(id) }
    }
    VRow {
        label: qsTr("Tier")
        hint: qsTr("Higher tiers are sharper and take longer; Streaming has only Medium and Ultra.")
        enabled: editor.supported; opacity: enabled ? 1 : 0.4
        VSeg {
            objectName: editor.namePrefix+"-sr-quality"
            options: veyra.srTierChoices(veyra.videoSrQuality)
            current: String(veyra.srTierOf(veyra.videoSrQuality))
            onPicked: id => veyra.videoSrQuality = veyra.srQualityFor(veyra.srAlgorithmOf(veyra.videoSrQuality), Number(id))
        }
    }
    // Supersampling: a single RTX Video SR pass at the target, shrunk into this size.
    VRow {
        visible: !editor.deblur
        label: qsTr("Supersample Downscale (SSAA)")
        hint: !editor.supported ? qsTr("Supersample downscale is currently available for RTX Video SR only")
            : veyra.dualSrEnabled ? qsTr("Not used while double SR is on; it returns when double SR is turned off.")
            : qsTr("Upscales higher then downsamples cleanly for fewer jaggies and lighter downstream NR/FG load. Recommended on 1080p/2K displays for near-4K edges.")
        enabled: editor.supported && !veyra.dualSrEnabled
        opacity: enabled ? 1 : 0.4
        VSelect {
            objectName: editor.namePrefix+"-sr-output"
            options: [{id:"0",label:qsTr("No shrink")},{id:"1",label:qsTr("Source size")},{id:"2",label:"2K"},{id:"3",label:"4K"},{id:"4",label:"5K"},{id:"5",label:"6K"},{id:"6",label:"7K"}]
            value: options.find(o=>o.id===String(veyra.srOutput))?.label||qsTr("No shrink")
            onPicked: id => veyra.srOutput=Number(id)
        }
    }
    // Smart SR: detect a source's render extent (console 4K output of a 1080p/1440p game),
    // invert that upscale and let the standard RTX Video SR enlarge the render instead.
    VRow {
        visible: !editor.deblur
        label: qsTr("Smart SR")
        hint: !editor.smartSrSupported ? qsTr("Smart SR currently supports RTX Video SR (Standard) only")
            : veyra.dualSrEnabled || veyra.srOutput !== 0 ? qsTr("Not used while double SR or the shrink after SR is on.")
            : qsTr("Consoles often upscale a 1080p or 1440p picture to a 4K output. When on, the actual render resolution is detected, the picture is restored to it exactly and then super-resolved; native pictures are processed as usual. For live video, SDR and HDR10. In list mode anti-aliasing then runs after SR.")
        enabled: editor.smartSrSupported && !veyra.dualSrEnabled && veyra.srOutput === 0
        opacity: enabled ? 1 : 0.4
        VSwitch { objectName: editor.namePrefix+"-smart-sr-toggle"; checked: veyra.smartSr; onToggled: checked => veyra.smartSr=checked }
    }
    Text { text: veyra.smartSrStatus; visible: text.length>0 && !editor.deblur && veyra.smartSr; color: Theme.t2; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true }
    VRow {
        visible: !editor.deblur
        label: qsTr("Double super resolution")
        hint: qsTr("Finish base SR, reduce its result, then run SR again. The two evaluations increase GPU time and memory.")
        enabled: editor.srAvailable
        opacity: enabled ? 1 : 0.4
        VSwitch { objectName: editor.namePrefix+"-dual-sr-toggle"; checked: veyra.dualSrEnabled; onToggled: checked => veyra.dualSrEnabled=checked }
    }
    ColumnLayout {
        objectName: editor.namePrefix+"-dual-sr-panel"
        visible: !editor.deblur && veyra.dualSrEnabled
        enabled: editor.srAvailable
        Layout.fillWidth: true
        spacing: 6
        VRow {
            label: qsTr("Reduce the first result to")
            hint: qsTr("This reduces the base SR result, not the original input. Select a size below both the base result and the second SR target.")
            VSelect {
                objectName: editor.namePrefix+"-sr-prescale"
                options: [{id:"1",label:"720p"},{id:"2",label:"900p"},{id:"3",label:"1080p"},{id:"4",label:"1440p"},{id:"manual",label:qsTr("Manual")}]
                value: editor.manual ? qsTr("Manual") : (options.find(o=>o.id===String(veyra.srPrescale))?.label||"1080p")
                onPicked: id => veyra.srPrescale=id==="manual"?175:Number(id)
            }
        }
        VRow {
            visible: editor.manual
            label: qsTr("Second-pass scale")
            value: Math.round(percent.displayedValue)+"%"
            VSlider {
                id: percent; objectName: editor.namePrefix+"-sr-prescale-percent"
                valueFromModel: true; from: 50; to: 90; stepSize: 5; live: false
                value: editor.manual?veyra.srPrescale-100:75
                onMoved: value => veyra.srPrescale=100+Math.round(value)
            }
        }
        VRow {
            label: qsTr("Second SR target")
            VSeg { objectName: editor.namePrefix+"-dual-sr-target"; options: editor.targets; current: String(veyra.dualSrTargetIndex); onPicked: id=>veyra.dualSrTargetIndex=Number(id) }
        }
        VRow {
            label: qsTr("Second SR algorithm")
            hint: qsTr("Independent of the base SR; any SR algorithm works. Both DLSS SR passes use the DLSS model above.")
            VSelect {
                objectName: editor.namePrefix+"-dual-sr-algorithm"
                implicitWidth: 210
                options: (veyra.srBackendChoices || []).filter(o => o.id !== "rtx-db")
                value: options.find(o => o.id === veyra.srAlgorithmOf(veyra.dualSrQuality))?.label || ""
                // Switching between RTX families keeps the tier; DLSS SR and FSR have none.
                onPicked: id => veyra.dualSrQuality = veyra.srQualityFor(id, veyra.srTierOf(veyra.dualSrQuality))
            }
        }
        VRow {
            visible: editor.secondRtx
            label: qsTr("Second SR tier")
            VSeg {
                objectName: editor.namePrefix+"-dual-sr-quality"
                options: veyra.srTierChoices(veyra.dualSrQuality)
                current: String(veyra.srTierOf(veyra.dualSrQuality))
                onPicked: id => veyra.dualSrQuality = veyra.srQualityFor(veyra.srAlgorithmOf(veyra.dualSrQuality), Number(id))
            }
        }
    }
    VRow {
        visible: editor.supported || editor.secondRtx
        enabled: editor.srAvailable
        opacity: enabled ? 1 : 0.4
        label: qsTr("Upscale strength (RTX VSR)")
        hint: qsTr("Controls RTX VSR 1.8.3 model blend strength (default 100%); lower if edges look overly sharp or painterly. Updates live without rebuild.")
        value: Math.round(vsrStr.displayedValue) + "%"
        VSlider {
            id: vsrStr
            objectName: editor.namePrefix + "-vsr-strength"
            from: 0; to: 100; stepSize: 5; live: false; valueFromModel: true
            value: veyra.vsrStrength
            onMoved: value => veyra.vsrStrength = Math.round(value)
        }
    }
    VRow {
        visible: editor.usesNis
        enabled: Support.available(veyra, "sr24")
        opacity: enabled ? 1 : 0.4
        label: qsTr("Sharpening (NVIDIA NIS)")
        hint: qsTr("Adjusts NVIDIA NIS spatial upscaling sharpness (default 25%); updates live with zero extra GPU cost.")
        value: Math.round(nisSharp.displayedValue) + "%"
        VSlider {
            id: nisSharp
            objectName: editor.namePrefix + "-nis-sharpness"
            from: 0; to: 100; stepSize: 5; live: false; valueFromModel: true
            value: veyra.nisSharpness
            onMoved: value => veyra.nisSharpness = Math.round(value)
        }
    }
    VRow {
        visible: editor.finalFsr
        enabled: Support.available(veyra, "sr5")
        opacity: enabled ? 1 : 0.4
        label: qsTr("FSR Super Resolution Version")
        hint: (veyra.fsrSrProviderText && veyra.fsrSrProviderText.length > 0)
              ? qsTr("Active version: %1 · Auto prefers the highest version supported by your driver; you can also lock FSR 3.1 or FSR 4 manually (requires hardware/driver support)").arg(veyra.fsrSrProviderText)
              : qsTr("Auto prefers the highest version supported by your driver; locking FSR 4 requires RX 9000 and an FSR 4-capable driver, otherwise reports an explicit error with fallback")
        VSeg {
            objectName: editor.namePrefix + "-fsr-sr-version"
            options: [{ id: "0", label: qsTr("Auto") }, { id: "1", label: "FSR 3.1" }, { id: "2", label: "FSR 4" }]
            current: String(veyra.fsrSrVersion || 0)
            onPicked: id => veyra.fsrSrVersion = Number(id)
        }
    }
    VRow {
        visible: editor.finalFsr
        enabled: Support.available(veyra, "sr5")
        opacity: enabled ? 1 : 0.4
        label: qsTr("Sharpening (FSR RCAS)")
        hint: qsTr("Boosts texture crispness; try 20–40% for soft video, or lower to 0 if text shows white halos.")
        value: Math.round(sharpness.displayedValue) + "%"
        VSlider {
            id: sharpness
            objectName: editor.namePrefix + "-fsr-sr-sharpness"
            from: 0; to: 100; stepSize: 1; live: false; valueFromModel: true
            value: veyra.fsrSrSharpness
            onMoved: value => veyra.fsrSrSharpness = Math.round(value)
        }
    }
    // Running sizes of double SR or supersampling, and why a choice did not apply.
    Text { text: veyra.srStageSummary; visible:text.length>0; color: Theme.t2; font.family: Theme.fontUi; font.pixelSize:11; wrapMode:Text.WordWrap; Layout.fillWidth:true }
    Text { text: veyra.srStageNote; visible:text.length>0; color:Theme.t2; font.pixelSize:11; wrapMode:Text.WordWrap; Layout.fillWidth:true }
}
