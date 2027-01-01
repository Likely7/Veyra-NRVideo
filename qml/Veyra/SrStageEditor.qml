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
                text: qsTr("当前源已是 4K，未放大")
                color: Theme.warn
                font.family: Theme.fontUi
                font.pixelSize: 12
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Text {
                text: qsTr("游戏机 4K 画面常由 1080p/1440p 放大输出，可一键开启智能超分先还原再超分；若希望同分辨率去糊锐化，可切换 1:1 AI 去模糊，或调高目标尺寸至 5K–8K。")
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
                    text: qsTr("一键开启智能超分")
                    onClicked: veyra.enableSmartSrOneClick()
                }
                VButton {
                    objectName: editor.namePrefix + "-sr-oneclick-deblur"
                    visible: Support.available(veyra, "sr13")
                    fontSize: 11
                    text: qsTr("切换 1:1 AI 去模糊")
                    onClicked: veyra.enableDeblurSrOneClick()
                }
            }
        }
    }
    VRow {
        visible: !editor.deblur
        label: qsTr("目标尺寸")
        hint: qsTr("基础超分的尺寸；设置缩回时为中间尺寸。")
        VSeg {
            objectName: editor.namePrefix+"-sr-target"
            // G2a: "跟随显示器" picks the size of the monitor the window is on (option; default off).
            options: [{id:"display",label:qsTr("跟随显示器")}].concat(editor.targets)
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
        label: qsTr("超分运动来源")
        hint: qsTr("供 DLSS / FSR / XeSS 时序重建参考运动信息")
        VSeg { options:[{id:"0",label:qsTr("零运动")},{id:"1",label:qsTr("光流")}]; current:String(veyra.srMotionSource); onPicked:id=>veyra.srMotionSource=Number(id) }
    }
    VRow {
        label: qsTr("档位")
        hint: qsTr("越高越清晰、越耗时；流媒体只有中和超高两档。")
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
        label: qsTr("先超清再缩回（超采样抗锯齿）")
        hint: !editor.supported ? qsTr("超采样缩回目前仅支持 RTX 视频超分")
            : veyra.dualSrEnabled ? qsTr("双重超分开启时不使用；关闭双重超分后恢复。")
            : qsTr("先放大到更高清再细腻缩回，锯齿更少，还能减轻后续画质增强和补帧的显卡负担。1080p/2K 屏想看接近 4K 边缘时推荐开。")
        enabled: editor.supported && !veyra.dualSrEnabled
        opacity: enabled ? 1 : 0.4
        VSelect {
            objectName: editor.namePrefix+"-sr-output"
            options: [{id:"0",label:qsTr("不缩回")},{id:"1",label:qsTr("片源尺寸")},{id:"2",label:"2K"},{id:"3",label:"4K"},{id:"4",label:"5K"},{id:"5",label:"6K"},{id:"6",label:"7K"}]
            value: options.find(o=>o.id===String(veyra.srOutput))?.label||qsTr("不缩回")
            onPicked: id => veyra.srOutput=Number(id)
        }
    }
    // Smart SR: detect a source's render extent (console 4K output of a 1080p/1440p game),
    // invert that upscale and let the standard RTX Video SR enlarge the render instead.
    VRow {
        visible: !editor.deblur
        label: qsTr("智能超分")
        hint: !editor.smartSrSupported ? qsTr("智能超分目前仅支持 RTX 视频超分（标准）")
            : veyra.dualSrEnabled || veyra.srOutput !== 0 ? qsTr("双重超分或超分后缩回开启时不使用。")
            : qsTr("游戏机常把 1080p、1440p 的画面放大成 4K 输出。开启后自动检测实际渲染分辨率，精确还原后再超分；原生画面照常处理。用于实时视频，支持 SDR 与 HDR10。列表模式的抗锯齿会移到超分之后执行。")
        enabled: editor.smartSrSupported && !veyra.dualSrEnabled && veyra.srOutput === 0
        opacity: enabled ? 1 : 0.4
        VSwitch { objectName: editor.namePrefix+"-smart-sr-toggle"; checked: veyra.smartSr; onToggled: checked => veyra.smartSr=checked }
    }
    Text { text: veyra.smartSrStatus; visible: text.length>0 && !editor.deblur && veyra.smartSr; color: Theme.t2; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true }
    // A video file enlarged from a lower resolution: the user states it, SR enlarges that instead.
    VRow {
        visible: !editor.deblur
        label: qsTr("视频放大前的分辨率")
        hint: !editor.smartSrSupported ? qsTr("仅支持 RTX 视频超分（标准）。")
            : veyra.isCapture ? qsTr("只用于视频文件；当前是采集画面。")
            : veyra.dualSrEnabled ? qsTr("双重超分开启时不使用。")
            : qsTr("有些视频是从低分辨率放大来的，例如 360p 放大成 1080p。指定后先还原再超分，画面更清楚。只用于当前文件的播放，不影响导出。")
        enabled: editor.smartSrSupported && !veyra.isCapture && !veyra.dualSrEnabled
        opacity: enabled ? 1 : 0.4
        VSelect {
            // As text: the list is read again with every media state, the choices change with the file only.
            readonly property string heights: (veyra.srSourceHeights||[]).join()
            objectName: editor.namePrefix+"-sr-source"
            options: [{id:"0",label:qsTr("不处理")},...heights.split(",").filter(h=>h).map(h=>({id:h,label:h+"p"}))]
            value: veyra.srSourceHeight>0?veyra.srSourceHeight+"p":qsTr("不处理")
            onPicked: id => veyra.srSourceHeight=Number(id)
        }
    }
    Text { objectName: editor.namePrefix+"-sr-source-status"; text: veyra.srSourceStatus||""; visible: text.length>0 && !editor.deblur; color: Theme.t2; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true }
    VRow {
        visible: !editor.deblur
        label: qsTr("双重超分")
        hint: qsTr("先完成基础超分，再将结果降低分辨率并执行第二次超分；两次执行独立，会增加耗时和显存。")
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
            label: qsTr("再次降低到")
            hint: qsTr("降低的是基础超分后的画面，不是原始输入；选项必须小于基础结果和第二次超分目标。")
            VSelect {
                objectName: editor.namePrefix+"-sr-prescale"
                options: [{id:"1",label:"720p"},{id:"2",label:"900p"},{id:"3",label:"1080p"},{id:"4",label:"1440p"},{id:"manual",label:qsTr("手动")}]
                value: editor.manual ? qsTr("手动") : (options.find(o=>o.id===String(veyra.srPrescale))?.label||"1080p")
                onPicked: id => veyra.srPrescale=id==="manual"?175:Number(id)
            }
        }
        VRow {
            visible: editor.manual
            label: qsTr("二次处理比例")
            value: Math.round(percent.displayedValue)+"%"
            VSlider {
                id: percent; objectName: editor.namePrefix+"-sr-prescale-percent"
                valueFromModel: true; from: 50; to: 90; stepSize: 5; live: false
                value: editor.manual?veyra.srPrescale-100:75
                onMoved: value => veyra.srPrescale=100+Math.round(value)
            }
        }
        VRow {
            label: qsTr("第二次超分到")
            VSeg { objectName: editor.namePrefix+"-dual-sr-target"; options: editor.targets; current: String(veyra.dualSrTargetIndex); onPicked: id=>veyra.dualSrTargetIndex=Number(id) }
        }
        VRow {
            label: qsTr("第二次超分算法")
            hint: qsTr("独立于基础超分，可以选任意一种超分；DLSS SR 两次共用上面的 DLSS 模型。")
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
            label: qsTr("第二次超分档位")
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
        label: qsTr("超分强度（RTX VSR）")
        hint: qsTr("控制 RTX VSR 1.8.3 模型融合强度（默认 100%）；觉得边缘过锐或有油画感时可适当调低，实时生效无需重建。")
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
        label: qsTr("画面锐化（NVIDIA NIS）")
        hint: qsTr("控制 NVIDIA NIS 空间超分锐化强度（默认 25%）；实时生效且不增加显卡耗时。")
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
        label: qsTr("FSR 超分版本")
        hint: (veyra.fsrSrProviderText && veyra.fsrSrProviderText.length > 0)
              ? qsTr("当前运行版本：%1 · 自动优先驱动支持的最高版本，也可手动锁定 FSR 3.1 或 FSR 4（需硬件/驱动支持）").arg(veyra.fsrSrProviderText)
              : qsTr("自动优先驱动支持的最高版本；锁定 FSR 4 需 RX 9000 与支持 FSR 4 的驱动，否则明确报错并可回退")
        VSeg {
            objectName: editor.namePrefix + "-fsr-sr-version"
            options: [{ id: "0", label: qsTr("自动") }, { id: "1", label: "FSR 3.1" }, { id: "2", label: "FSR 4" }]
            current: String(veyra.fsrSrVersion || 0)
            onPicked: id => veyra.fsrSrVersion = Number(id)
        }
    }
    VRow {
        visible: editor.finalFsr
        enabled: Support.available(veyra, "sr5")
        opacity: enabled ? 1 : 0.4
        label: qsTr("画面锐化（FSR 内置）")
        hint: qsTr("提升纹理清晰度；画面偏糊调至 20–40%，文字出现白边则调低或设 0。")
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
