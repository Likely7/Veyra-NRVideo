import QtQuick
import QtQuick.Layouts

VSubGroup {
    id: root
    property var bridge: veyra
    property string namePrefix: objectName
    Layout.fillWidth: true
    label: qsTr("补帧保护")
    expanded: true
    VRow {
        label: qsTr("剔除所有效果")
        hintBelow: true
        hint: qsTr("识别到的 HUD 显示原画，保留文字和准星的清晰度。只开画质增强时也可使用。")
        VSwitch {
            objectName: root.namePrefix + "-hud-all-effects"
            checked: root.bridge.hudAllEffects
            onToggled: checked => root.bridge.hudAllEffects = checked
        }
    }
    VRow {
        label: qsTr("GTA6 HUD 自动锁定")
        visible: root.bridge.hudAllEffects || root.bridge.fgBackendName !== "xess"
        hint: qsTr("自动识别画面中持续静止的文字和边缘。")
        VSwitch {
            objectName: root.namePrefix + "-hud-lock-switch"
            checked: root.bridge.hudLock
            onToggled: checked => root.bridge.hudLock = checked
        }
    }
    VRow {
        label: qsTr("GTA6 准心/HUD 保护")
        hint: qsTr("可自动识别中心准星，也可在指定区域内识别。")
        VSelect {
            objectName: root.objectName + "-mode"
            title: qsTr("GTA6 准心/HUD 保护")
            options: [
                {id:"0", label:qsTr("关闭")},
                {id:"1", label:qsTr("自动 · 画面中心")},
                {id:"2", label:qsTr("框内 · 手绘区域")}
            ]
            value: (options[root.bridge.hudProtect] || options[0]).label
            onPicked: id => root.bridge.hudProtect = Number(id)
        }
    }
    Loader {
        Layout.fillWidth: true
        active: root.bridge.hudProtect === 2
        visible: active
        sourceComponent: MaskEditor {
            bridge: root.bridge
            hud: true
            namePrefix: root.objectName
        }
    }
    VRow {
        label: qsTr("GTA6 游戏字幕防拖影")
        hint: qsTr("识别画面下方的内嵌字幕，补帧前清除字形，生成后贴回。")
        VSwitch {
            objectName: root.namePrefix + "-subtitle-hold"
            checked: root.bridge.subtitleHold === true
            onToggled: on => root.bridge.subtitleHold = on
        }
    }
    DynamicHudRow { backend: root.bridge; namePrefix: root.namePrefix }
    VRow {
        label: qsTr("补帧防闪烁")
        enabled: root.bridge.fgBackendName !== "xess"
        opacity: enabled ? 1 : 0.45
        hint: root.bridge.fgBackendName === "xess"
              ? qsTr("当前补帧方式（XeSS）不支持，切换其他补帧方式可用。")
              : qsTr("抑制 30 帧补帧移动时树叶、细纹理的明暗闪烁与发糊（SDR / HDR 均适用）。")
        VSwitch {
            objectName: root.namePrefix + "-fg-anti-flicker"
            checked: root.bridge.fgAntiFlicker === true
            onToggled: on => root.bridge.fgAntiFlicker = on
        }
    }
}
