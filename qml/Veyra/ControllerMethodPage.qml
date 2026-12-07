import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

ColumnLayout {
    id: page

    objectName: "controller-panel-method-page"
    property var bridge: null
    property var input: null
    property bool xbox: false
    property bool captureOnly: true
    readonly property bool keyboard: xbox
        ? (input?.xboxKeyboardEnabled ?? input?.keyboardEnabled) === true
        : (input?.ps5KeyboardEnabled ?? input?.keyboardEnabled) === true
    readonly property var control: (xbox ? bridge?.xboxControl : captureOnly ? bridge?.ps5Control : bridge?.ps5) || ({})
    readonly property string padName: control.pad || (control.controller ? qsTr("已检测到手柄") : "")
    readonly property string padDetail: padName.length > 0 && !xbox
        ? qsTr("%1 · %2").arg(padName).arg(control.gyro === true ? qsTr("有陀螺仪") : qsTr("无陀螺仪"))
        : padName
    readonly property bool defaultProfile: !input?.profile || input.profile === "默认"
    property bool showDefaultHint: false
    property bool padMapOpen: false
    property int padMapSource: -1
    signal methodPicked()

    ConsolePadLabels { id: padLabels; xbox: page.xbox }
    // Same order and bits as GamepadButtonMap::identity(). Source 15 is SDL Misc1.
    readonly property var defaultPadMap: [
        1, 2, 4, 8,
        8192, 32768, 4096,
        1024, 2048, 256, 512,
        64, 128, 16, 32,
        0, 0, 0, 0, 0,
        16384,
        0, 0, 0, 0, 0
    ]
    readonly property int touchpadBit: 16384
    readonly property var padMap: {
        const saved = bridge && bridge.gamepadButtonMap
        return saved && saved.length === 26 ? saved : defaultPadMap
    }
    readonly property bool extraKeyIsTouchpad: padMap.length > 15 && padMap[15] === touchpadBit
    readonly property var padSources: [
        xbox ? "A" : qsTr("下方键"), xbox ? "B" : qsTr("右方键"),
        xbox ? "X" : qsTr("左方键"), xbox ? "Y" : qsTr("上方键"),
        xbox ? "View" : qsTr("返回键"), xbox ? "Xbox" : qsTr("向导键"),
        xbox ? "Menu" : qsTr("开始键"),
        qsTr("左摇杆按下"), qsTr("右摇杆按下"),
        xbox ? "LB" : qsTr("左肩键"), xbox ? "RB" : qsTr("右肩键"),
        qsTr("十字键 上"), qsTr("十字键 下"), qsTr("十字键 左"), qsTr("十字键 右"),
        qsTr("额外键"),
        qsTr("右拨片 1"), qsTr("左拨片 1"), qsTr("右拨片 2"), qsTr("左拨片 2"),
        qsTr("触摸板"),
        qsTr("额外键 2"), qsTr("额外键 3"), qsTr("额外键 4"), qsTr("额外键 5"), qsTr("额外键 6")
    ]
    readonly property var padTargetItems: {
        const names = padLabels.names
        const items = [{bit: 0, label: qsTr("不转发")}]
        for (let action = 0; action < 16; ++action)
            items.push({bit: 1 << action, label: names[action]})
        return items
    }
    readonly property string touchpadSourceText: {
        const names = []
        for (let i = 0; i < padMap.length && i < padSources.length; ++i)
            if (padMap[i] === touchpadBit) names.push(padSources[i])
        return qsTr("当前触摸板按键：%1").arg(names.length ? names.join("、") : qsTr("未映射"))
    }
    function assignPad(source, target) {
        if (bridge && bridge.setGamepadButton) bridge.setGamepadButton(source, target)
    }
    function padTargetLabel(bit) {
        const choice = padTargetItems.find(item => item.bit === bit)
        return choice ? choice.label : qsTr("不转发")
    }

    spacing: 12

    function pick(keyboardMode) {
        if (!input) return
        input.keyboardEnabled = keyboardMode
        showDefaultHint = keyboardMode && defaultProfile
        methodPicked()
    }

    component MethodCard: AbstractButton {
        id: choice
        property string description: ""
        property string iconName: ""
        property bool chosen: false
        readonly property bool emphasized: chosen || activeFocus

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        padding: 12
        implicitHeight: Math.max(72, contentItem.implicitHeight + topPadding + bottomPadding)
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        Accessible.name: text
        Accessible.description: description
        Keys.onReturnPressed: clicked()

        background: Rectangle {
            radius: Theme.rCard
            color: choice.chosen ? Theme.accentSoft : choice.hovered ? Theme.card3 : Theme.card2
            border.width: choice.emphasized ? 2 : 1
            border.color: choice.emphasized ? Theme.accent : Theme.stroke2
        }

        contentItem: RowLayout {
            spacing: 10

            VIcon {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 2
                name: choice.iconName
                size: 20
                color: choice.chosen ? Theme.accent : Theme.t2
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 5

                Text {
                    Layout.fillWidth: true
                    text: choice.text
                    color: Theme.t1
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsBody
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                Text {
                    Layout.fillWidth: true
                    text: choice.description
                    color: Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsSmall
                    wrapMode: Text.Wrap
                }
            }

            VIcon {
                Layout.alignment: Qt.AlignTop
                visible: choice.chosen
                name: "check"
                color: Theme.accent
            }
        }
    }

    MethodCard {
        objectName: "controller-panel-method-physical"
        enabled: !!page.input
        text: qsTr("实体手柄")
        description: qsTr("直接使用这台电脑上的手柄，串流软件创建的虚拟手柄也可用。")
        iconName: "gamepad"
        chosen: !page.keyboard
        onClicked: page.pick(false)
    }

    MethodCard {
        objectName: "controller-panel-method-keyboard"
        enabled: !!page.input
        text: qsTr("键盘鼠标")
        description: qsTr("用键鼠模拟手柄，可改键位和瞄准手感。")
        iconName: "sliders"
        chosen: page.keyboard
        onClicked: page.pick(true)
    }

    Rectangle {
        objectName: "controller-panel-physical-pad"
        Layout.fillWidth: true
        visible: !page.keyboard
        implicitHeight: deviceInfo.implicitHeight + 24
        color: Theme.card2
        radius: Theme.rCard
        border.width: 1
        border.color: Theme.stroke2
        RowLayout {
            id: deviceInfo
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 10
            VIcon { name: "gamepad"; color: Theme.t2 }
            Text {
                Layout.fillWidth: true
                text: page.padDetail || qsTr("未检测到手柄")
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
        }
    }

    Rectangle {
        id: gyroAimCard
        objectName: "controller-panel-gyro-aim"
        Layout.fillWidth: true
        visible: !page.keyboard && !page.xbox && !!page.bridge
        implicitHeight: gyroCol.implicitHeight + 24
        color: Theme.card2
        radius: Theme.rCard
        border.width: 1
        border.color: Theme.stroke2
        readonly property var cfg: page.bridge?.ps5GyroAim ?? ({})
        readonly property int mode: Number(cfg.mode ?? 0)
        readonly property bool activeMode: mode > 0

        ColumnLayout {
            id: gyroCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    text: qsTr("陀螺仪瞄准（映射右摇杆）")
                    color: Theme.t1
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsBody
                    font.weight: Font.DemiBold
                }
                ControllerPanelButton {
                    objectName: "controller-panel-gyro-l2-cal"
                    text: qsTr("L2 自动校准")
                    enabled: page.control.gyro === true
                    onClicked: page.bridge?.ps5L2AutoCalibrate?.()
                }
                ControllerPanelButton {
                    objectName: "controller-panel-gyro-cal"
                    text: qsTr("静止校准")
                    enabled: page.control.gyro === true
                    onClicked: page.bridge?.ps5Calibrate?.()
                }
            }

            Text {
                id: l2CalStatusText
                objectName: "controller-panel-gyro-cal-status"
                Layout.fillWidth: true
                property string statusStr: String(gyroAimCard.cfg.calStatus ?? "")
                visible: statusStr.length > 0
                text: statusStr
                color: Theme.accent
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsSmall
                wrapMode: Text.WordWrap
            }

            VRow {
                label: qsTr("启用方式")
                VSelect {
                    id: gyroModeBox
                    objectName: "controller-panel-gyro-mode"
                    implicitWidth: 168
                    readonly property var modeOptions: [
                        { id: "0", label: qsTr("关闭") },
                        { id: "1", label: qsTr("仅按住 L2 瞄准") },
                        { id: "3", label: qsTr("L2 瞄准或 R2 开火") }
                    ]
                    value: {
                        const m = String(gyroAimCard.mode)
                        const hit = modeOptions.find(o => o.id === m)
                        return hit ? hit.label : qsTr("关闭")
                    }
                    options: modeOptions
                    onPicked: id => page.bridge?.ps5GyroAimSet?.("mode", Number(id))
                }
            }

            VRow {
                visible: gyroAimCard.activeMode
                label: qsTr("横向灵敏度")
                RowLayout {
                    spacing: 8
                    VSlider {
                        id: gyroSensX
                        objectName: "controller-panel-gyro-sens-x"
                        Layout.preferredWidth: 120
                        from: 0.2; to: 8.0; stepSize: 0.1
                        valueFromModel: true
                        value: Number(gyroAimCard.cfg.sensX ?? 1.5)
                        defaultValue: 1.5
                        resettable: true
                        live: false
                        onMoved: v => page.bridge?.ps5GyroAimSet?.("sensX", v)
                    }
                    VSliderValue {
                        Layout.minimumWidth: 44
                        text: Number(gyroSensX.displayedValue).toFixed(2) + "×"
                        slider: gyroSensX
                    }
                }
            }

            VRow {
                visible: gyroAimCard.activeMode
                label: qsTr("纵向灵敏度")
                RowLayout {
                    spacing: 8
                    VSlider {
                        id: gyroSensY
                        Layout.preferredWidth: 120
                        from: 0.2; to: 8.0; stepSize: 0.1
                        valueFromModel: true
                        value: Number(gyroAimCard.cfg.sensY ?? 1.8)
                        defaultValue: 1.8
                        resettable: true
                        live: false
                        onMoved: v => page.bridge?.ps5GyroAimSet?.("sensY", v)
                    }
                    VSliderValue {
                        Layout.minimumWidth: 44
                        text: Number(gyroSensY.displayedValue).toFixed(2) + "×"
                        slider: gyroSensY
                    }
                }
            }

            VRow {
                visible: gyroAimCard.activeMode
                label: qsTr("游戏死区补偿")
                RowLayout {
                    spacing: 8
                    VSlider {
                        id: gyroDz
                        Layout.preferredWidth: 120
                        from: 0.0; to: 0.30; stepSize: 0.01
                        valueFromModel: true
                        value: Number(gyroAimCard.cfg.deadzone ?? 0.12)
                        defaultValue: 0.12
                        resettable: true
                        live: false
                        onMoved: v => page.bridge?.ps5GyroAimSet?.("deadzone", v)
                    }
                    VSliderValue {
                        Layout.minimumWidth: 44
                        text: Math.round(gyroDz.displayedValue * 100) + "%"
                        slider: gyroDz
                    }
                }
            }

            VRow {
                visible: gyroAimCard.activeMode
                label: qsTr("响应曲线反演")
                RowLayout {
                    spacing: 8
                    VSlider {
                        id: gyroCurve
                        Layout.preferredWidth: 120
                        from: 0.8; to: 2.6; stepSize: 0.05
                        valueFromModel: true
                        value: Number(gyroAimCard.cfg.curve ?? 1.0)
                        defaultValue: 1.0
                        resettable: true
                        live: false
                        onMoved: v => page.bridge?.ps5GyroAimSet?.("curve", v)
                    }
                    VSliderValue {
                        Layout.minimumWidth: 44
                        text: Number(gyroCurve.displayedValue).toFixed(2)
                        slider: gyroCurve
                    }
                }
            }

            VRow {
                visible: gyroAimCard.activeMode
                label: qsTr("防手抖阈值")
                RowLayout {
                    spacing: 8
                    VSlider {
                        id: gyroTight
                        Layout.preferredWidth: 120
                        from: 0.0; to: 0.08; stepSize: 0.002
                        valueFromModel: true
                        value: Number(gyroAimCard.cfg.tightening ?? 0.0)
                        defaultValue: 0.0
                        resettable: true
                        live: false
                        onMoved: v => page.bridge?.ps5GyroAimSet?.("tightening", v)
                    }
                    VSliderValue {
                        Layout.minimumWidth: 44
                        text: Number(gyroTight.displayedValue).toFixed(3)
                        slider: gyroTight
                    }
                }
            }

            VRow {
                visible: gyroAimCard.activeMode
                label: qsTr("重力空间投影（Player Space）")
                VSwitch {
                    checked: gyroAimCard.cfg.playerSpace !== false
                    onToggled: on => page.bridge?.ps5GyroAimSet?.("playerSpace", on)
                }
            }

            VRow {
                visible: gyroAimCard.activeMode
                label: qsTr("反转垂直轴")
                VSwitch {
                    checked: gyroAimCard.cfg.invertY === true
                    onToggled: on => page.bridge?.ps5GyroAimSet?.("invertY", on)
                }
            }
        }
    }

    Text {
        Layout.fillWidth: true
        objectName: "controller-panel-default-binding-hint"
        visible: page.keyboard && page.showDefaultHint && page.defaultProfile
        text: qsTr("已套用默认键位，可在「键位」里修改。")
        color: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.Wrap
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.minimumHeight: Theme.rowMinHeight
        visible: page.keyboard
        spacing: 10

        Text {
            Layout.fillWidth: true
            text: qsTr("档案")
            color: Theme.t1
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
        }
        Basic.ComboBox {
            id: profiles
            objectName: "controller-panel-method-profile"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: Theme.ctlHeight
            model: page.input?.profiles || []
            currentIndex: model.indexOf(page.input?.profile || "")
            Accessible.name: qsTr("档案")
            onActivated: page.input?.selectProfile(currentText)
            background: Rectangle {
                radius: Theme.rCtl
                color: Theme.card2
                border.width: 1
                border.color: profiles.activeFocus ? Theme.accent : Theme.stroke2
            }
            contentItem: Text {
                leftPadding: 10
                rightPadding: Theme.ctlHeight
                text: profiles.displayText === "默认" ? qsTr("默认") : profiles.displayText
                textFormat: Text.PlainText
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
            indicator: VIcon {
                x: profiles.width - width - 10
                y: (profiles.height - height) / 2
                name: "down"
                color: Theme.t2
            }
            popup: Popup {
                y: profiles.height
                width: profiles.width
                padding: 4
                implicitHeight: Math.min(220, contentItem.implicitHeight + padding * 2)
                background: Rectangle { radius: Theme.rCtl; color: Theme.popover; border.color: Theme.stroke2 }
                contentItem: ListView {
                    clip: true
                    implicitHeight: contentHeight
                    model: profiles.popup.visible ? profiles.delegateModel : null
                    currentIndex: profiles.highlightedIndex
                    ScrollBar.vertical: VScrollBar {}
                }
            }
            delegate: ItemDelegate {
                required property string modelData
                required property int index
                width: ListView.view ? ListView.view.width : profiles.width
                highlighted: index === profiles.highlightedIndex
                contentItem: Text {
                    text: modelData === "默认" ? qsTr("默认") : modelData
                    textFormat: Text.PlainText
                    color: Theme.t1
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsBody
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle { radius: Theme.rCtl; color: highlighted ? Theme.card3 : "transparent" }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.minimumHeight: Theme.rowMinHeight
        visible: page.keyboard
        spacing: 10

        Text {
            Layout.fillWidth: true
            text: qsTr("同时转发实体手柄")
            color: Theme.t1
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
            wrapMode: Text.Wrap
        }

        VSwitch {
            objectName: "controller-panel-method-mix-physical"
            checked: page.input?.tuning?.mixPhysical !== false
            activeFocusOnTab: true
            border.width: activeFocus ? 1 : 0
            border.color: Theme.accent
            Accessible.role: Accessible.CheckBox
            Accessible.name: qsTr("同时转发实体手柄")
            Accessible.checked: checked
            onToggled: on => page.input?.setTuning("mixPhysical", on)
        }
    }

    ColumnLayout {
        objectName: "controller-panel-pad-map"
        Layout.fillWidth: true
        visible: !page.keyboard
        spacing: 8

        Text {
            Layout.fillWidth: true
            text: qsTr("自定义按键")
            color: Theme.t1
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("第三方手柄没有触摸板时，可以把额外键或拨片映射成触摸板按下。其它按键也能改。")
            color: Theme.t2
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsSmall
            wrapMode: Text.Wrap
        }
        Text {
            objectName: "controller-panel-touchpad-sources"
            Layout.fillWidth: true
            text: page.touchpadSourceText
            color: Theme.t1
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsSmall
            wrapMode: Text.Wrap
        }
        ControllerPanelButton {
            objectName: "controller-panel-touchpad-from-extra"
            Layout.fillWidth: true
            text: page.extraKeyIsTouchpad ? qsTr("取消额外键的触摸板映射") : qsTr("把额外键映射为触摸板")
            onClicked: page.assignPad(15, page.extraKeyIsTouchpad ? 0 : page.touchpadBit)
        }
        ControllerPanelButton {
            objectName: "controller-panel-pad-map-reset"
            Layout.fillWidth: true
            ghost: true
            text: qsTr("恢复默认按键")
            onClicked: page.bridge && page.bridge.resetGamepadButtonMap && page.bridge.resetGamepadButtonMap()
        }
        ControllerPanelButton {
            objectName: "controller-panel-pad-map-more"
            Layout.fillWidth: true
            ghost: true
            text: page.padMapOpen ? qsTr("收起全部按键") : qsTr("自定义全部按键")
            onClicked: page.padMapOpen = !page.padMapOpen
        }
        ColumnLayout {
            Layout.fillWidth: true
            visible: page.padMapOpen
            spacing: 4
            Repeater {
                model: page.padSources.length
                delegate: RowLayout {
                    required property int index
                    Layout.fillWidth: true
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: page.padSources[index]
                        color: Theme.t1
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsSmall
                        elide: Text.ElideRight
                    }
                    ControllerPanelButton {
                        objectName: "controller-panel-pad-source-" + index
                        text: page.padTargetLabel(page.padMap[index] || 0)
                        onClicked: {
                            page.padMapSource = index
                            padTargetMenu.openAt(this, "down")
                        }
                    }
                }
            }
        }
    }

    VMenu {
        id: padTargetMenu
        objectName: "controller-panel-pad-target-menu"
        title: page.padMapSource >= 0 ? page.padSources[page.padMapSource] : ""
        items: page.padTargetItems
        onPicked: (index, item) => page.assignPad(page.padMapSource, item.bit)
    }
}
