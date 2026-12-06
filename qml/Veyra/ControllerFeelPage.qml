// SPDX-License-Identifier: GPL-3.0-only
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

ColumnLayout {
    id: page
    objectName: advanced ? "controller-panel-advanced" : "controller-panel-feel"

    property var input: null
    property bool xbox: false
    property bool driving: false
    property bool advanced: false
    property bool splitAxes: false
    signal methodRequested()

    readonly property var tune: input?.tuning ?? ({})
    readonly property bool physicalAim: tune.physicalAim === true
    readonly property bool mouseLook: tune.mouseLook !== false
    readonly property bool keyboardEnabled: input?.keyboardEnabled === true
    readonly property bool showing: visible && Window.window?.visible === true
    readonly property bool liveInput: input?.previewing === true || input?.ps5Captured === true
        || input?.xboxCaptured === true
    readonly property var pad: showing ? input?.padState ?? ({}) : ({})
    readonly property real fullSpeed: physicalAim
        ? Number(tune.aimFullSpeed ?? 25) / Math.max(.1, Number(tune.aimHorizontal ?? 1))
        : Number(pad.legacyFullSpeed ?? 0)
    readonly property real stickMagnitude: Math.min(1, Math.hypot(pad.rightX ?? 0, pad.rightY ?? 0))
    readonly property int saturation: Math.round(pad.fullStickPct ?? 0)

    spacing: 12

    function requestReset() {
        if (input) dialogs.resetConfirm.open()
    }
    function cancelReset() {
        if (!dialogs.resetConfirm.opened) return false
        dialogs.resetConfirm.close()
        return true
    }

    ConsolePadLabels { id: labels; xbox: page.xbox }

    component Hint: Text {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.Wrap
        color: Theme.t2
    }

    component FeelSwitch: VSwitch {
        id: control
        property string label: ""
        activeFocusOnTab: enabled
        Accessible.role: Accessible.CheckBox
        Accessible.name: label
        Accessible.checked: checked
        border.width: activeFocus ? 2 : 0
        border.color: Theme.t1
    }

    component ToggleRow: VRow {
        id: row
        required property string setting
        property bool initial: false
        enabled: page.input !== null
        FeelSwitch {
            label: row.label
            objectName: "controller-panel-tune-" + row.setting
            checked: (page.tune[row.setting] ?? row.initial) === true
            onToggled: on => page.input?.setTuning(row.setting, on)
        }
    }

    component FeelSection: VSubGroup {
        id: section
        Layout.fillWidth: true
        instantExpansion: true
    }

    component FeelSelect: Basic.ComboBox {
        id: choice
        property string label: ""
        property string selected: ""
        property string placeholder: ""
        property var options: []
        signal picked(string id)

        implicitWidth: 158
        implicitHeight: Math.max(Theme.ctlHeight, contentItem.implicitHeight + 8)
        textRole: "label"
        valueRole: "id"
        model: options
        currentIndex: options.findIndex(option => option.id === selected)
        displayText: currentIndex < 0 ? placeholder : currentText
        onActivated: index => {
            picked(options[index].id)
            // A one-shot action keeps its prompt. A rejected model change keeps
            // displaying the last saved value.
            currentIndex = Qt.binding(() => options.findIndex(option => option.id === selected))
        }
        Accessible.name: label

        background: Rectangle {
            radius: Theme.rCtl
            color: Theme.card2
            border.color: choice.activeFocus ? Theme.accent : Theme.stroke2
        }
        contentItem: Text {
            leftPadding: 10
            rightPadding: 24
            text: choice.displayText
            color: Theme.t1
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
        }
        indicator: VIcon {
            x: choice.width - 20
            y: (choice.height - size) / 2
            name: "down"
            size: 14
            color: Theme.t2
        }
        delegate: Basic.ItemDelegate {
            id: option
            required property int index
            required property var modelData
            width: choice.width
            implicitHeight: Math.max(Theme.ctlHeight, contentItem.implicitHeight + 10)
            highlighted: choice.highlightedIndex === index
            background: Rectangle { radius: Theme.rCtl; color: option.highlighted ? Theme.card3 : Theme.card }
            contentItem: Text {
                text: option.modelData.label
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
                wrapMode: Text.Wrap
                verticalAlignment: Text.AlignVCenter
            }
        }
        popup.background: Rectangle {
            radius: Theme.rCtl
            color: Theme.card
            border.color: Theme.stroke2
        }
    }

    component TuneSlider: VRow {
        id: sliderRow
        required property string setting
        property real minimum: 0
        required property real maximum
        required property real step
        required property real initial
        property real scaleFactor: 1
        property int decimals: 0
        property string unit: ""
        property bool axisControl: false
        property string alsoUpdate: ""
        readonly property real amount: Number(page.tune[setting] ?? initial)

        hintBelow: true
        enabled: page.mouseLook && page.input !== null
        RowLayout {
            spacing: 8
            VSlider {
                id: slider
                objectName: "controller-panel-tune-" + sliderRow.setting
                Layout.preferredWidth: Math.min(132, Math.max(92, page.width * .34))
                Layout.minimumWidth: 92
                from: sliderRow.minimum
                to: sliderRow.maximum
                stepSize: sliderRow.step
                valueFromModel: true
                value: sliderRow.amount
                defaultValue: sliderRow.initial
                resettable: true
                live: false
                enabledControl: sliderRow.enabled
                inputScale: sliderRow.scaleFactor
                inputDecimals: sliderRow.decimals
                Accessible.role: Accessible.Slider
                Accessible.name: sliderRow.label
                onMoved: value => {
                    page.input?.setTuning(sliderRow.setting, value)
                    if (sliderRow.alsoUpdate.length)
                        page.input?.setTuning(sliderRow.alsoUpdate, value)
                }
            }
            VSliderValue {
                Layout.minimumWidth: 48
                text: Number(slider.displayedValue * sliderRow.scaleFactor).toFixed(sliderRow.decimals)
                    + sliderRow.unit
                slider: slider
            }
            ControllerPanelButton {
                objectName: "controller-panel-axis-link"
                visible: sliderRow.axisControl
                icon: true
                iconName: page.splitAxes ? "unlink" : "split"
                tip: page.splitAxes ? qsTr("Link horizontal and vertical axes") : qsTr("Adjust axes separately")
                onClicked: page.splitAxes = !page.splitAxes
            }
        }
    }

    component TuneList: Repeater {
        delegate: TuneSlider {
            required property var modelData
            setting: modelData.id
            label: modelData.label
            hint: modelData.hint ?? ""
            minimum: modelData.min ?? 0
            maximum: modelData.max
            step: modelData.step
            initial: modelData.initial
            scaleFactor: modelData.scale ?? 1
            decimals: modelData.decimals ?? 0
            unit: modelData.unit ?? ""
            visible: !modelData.showWhen || page.tune[modelData.showWhen] === true
        }
    }

    component ResponseGraph: Canvas {
        id: graph
        property bool measured: false
        readonly property var settings: page.tune
        readonly property color graphFill: Theme.card2
        readonly property color graphLine: Theme.accent
        Layout.fillWidth: true
        Layout.preferredHeight: 64
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Aim curve")

        onSettingsChanged: if (visible) requestPaint()
        onGraphFillChanged: if (visible) requestPaint()
        onGraphLineChanged: if (visible) requestPaint()
        onWidthChanged: if (visible) requestPaint()
        onVisibleChanged: if (visible) requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = graphFill
            ctx.fillRect(0, 0, width, height)
            ctx.strokeStyle = graphLine
            ctx.lineWidth = 2
            ctx.beginPath()
            const left = 2
            const bottom = height - 2
            const graphWidth = width - 4
            const graphHeight = height - 4
            ctx.moveTo(left, bottom)
            if (measured) {
                const rates = settings.measuredRates ?? []
                if (rates.length !== 9) return
                const steps = [.02, .05, .10, .20, .35, .50, .65, .80, 1.]
                const deadzone = Number(settings.measuredDeadzone ?? 0)
                ctx.lineTo(left + graphWidth * deadzone, bottom)
                for (let index = 0; index < steps.length; ++index) {
                    const position = deadzone + (1 - deadzone) * steps[index]
                    ctx.lineTo(left + graphWidth * position, bottom - graphHeight * rates[index])
                }
            } else {
                for (let index = 1; index <= 100; ++index) {
                    const position = index / 100
                    const input = Math.max(0, position - (settings.inputDeadzone ?? 0))
                    const ramp = Math.min(1, Math.max(0, (input - .10) / .35))
                    const level = Math.min(1, input * (1 + ((settings.turnBoost ?? 1) - 1)
                        * ramp * ramp * (3 - 2 * ramp)))
                    const curve = level < .45 ? .45 * Math.pow(level / .45, settings.curve ?? 1) : level
                    const compensation = settings.deadzone ?? 0
                    const output = input > 0 ? compensation + (1 - compensation) * curve : 0
                    ctx.lineTo(left + graphWidth * position, bottom - graphHeight * output)
                }
            }
            ctx.stroke()
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: !page.advanced
        spacing: 12

        ToggleRow {
            label: qsTr("Mouse controls right stick")
            setting: "mouseLook"
            initial: true
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Hint { text: qsTr("Presets"); color: Theme.t1 }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: [
                        {index: 1, label: qsTr("Third-person")},
                        {index: 0, label: qsTr("Low-deadzone FPS")},
                        {index: 2, label: qsTr("Linear")}
                    ]
                    delegate: ControllerPanelButton {
                        required property var modelData
                        objectName: "controller-panel-feel-template-" + modelData.index
                        text: modelData.label
                        enabled: page.mouseLook && page.input !== null
                        onClicked: page.input?.useTemplate(modelData.index)
                    }
                }
            }
        }

        VRow {
            label: qsTr("Mouse hardware DPI")
            hint: qsTr("Match the DPI set in your mouse driver. Use sensitivity to change aim speed.")
            hintBelow: true
            enabled: page.mouseLook && page.input !== null
            RowLayout {
                spacing: 6
                Basic.SpinBox {
                    id: dpi
                    objectName: "controller-panel-tune-dpi"
                    Layout.preferredWidth: 120
                    implicitHeight: Theme.ctlHeight
                    leftPadding: 26
                    rightPadding: 26
                    topPadding: 0
                    bottomPadding: 0
                    from: 200
                    to: 6400
                    stepSize: 50
                    editable: true
                    value: Math.round(Number(page.tune.dpi ?? 800))
                    Accessible.name: qsTr("Mouse hardware DPI")
                    onValueModified: page.input?.setTuning("dpi", value)
                    background: Rectangle {
                        radius: Theme.rCtl
                        color: Theme.card2
                        border.color: dpi.activeFocus ? Theme.accent : Theme.stroke2
                    }
                    contentItem: TextInput {
                        text: dpi.displayText
                        validator: dpi.validator
                        selectByMouse: true
                        inputMethodHints: Qt.ImhDigitsOnly
                        color: Theme.t1
                        selectedTextColor: Theme.accentInk
                        selectionColor: Theme.accent
                        horizontalAlignment: TextInput.AlignHCenter
                        verticalAlignment: TextInput.AlignVCenter
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.fsBody
                    }
                    down.indicator: VIcon {
                        name: "minus"
                        size: 18
                        x: 6
                        y: (dpi.height - size) / 2
                        color: dpi.down.pressed ? Theme.accent : Theme.t1
                    }
                    up.indicator: VIcon {
                        name: "plus"
                        size: 18
                        x: dpi.width - size - 6
                        y: (dpi.height - size) / 2
                        color: dpi.up.pressed ? Theme.accent : Theme.t1
                    }
                }
                ControllerPanelButton {
                    objectName: "controller-panel-dpi-confirm"
                    visible: page.tune.dpiConfirmed === false
                    text: qsTr("Confirm")
                    onClicked: page.input?.setTuning("dpiConfirmed", true)
                }
            }
        }

        TuneSlider {
            setting: page.physicalAim ? "aimHorizontal" : "horizontal"
            label: page.splitAxes ? qsTr("Horizontal sensitivity") : qsTr("Sensitivity")
            minimum: .1; maximum: 6; step: page.physicalAim ? .05 : .1
            initial: 1; decimals: page.physicalAim ? 2 : 1; unit: "×"
            axisControl: true
            alsoUpdate: page.splitAxes ? "" : (page.physicalAim ? "aimVertical" : "vertical")
        }
        TuneSlider {
            visible: page.splitAxes
            setting: page.physicalAim ? "aimVertical" : "vertical"
            label: qsTr("Vertical sensitivity")
            minimum: .1; maximum: 6; step: page.physicalAim ? .05 : .1
            initial: 1; decimals: page.physicalAim ? 2 : 1; unit: "×"
        }
        ToggleRow {
            label: qsTr("Invert vertical axis")
            setting: "invertY"
            enabled: page.mouseLook && page.input !== null
        }

        Rectangle {
            Layout.fillWidth: true
            visible: page.mouseLook && page.fullSpeed > 0
            implicitHeight: readout.implicitHeight + 16
            radius: Theme.rCard
            color: Theme.card2
            border.color: Theme.stroke2
            RowLayout {
                id: readout
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 8
                spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Hint { text: qsTr("About %1 cm/s horizontally for full right stick").arg(page.fullSpeed.toFixed(1)) }
                    Hint {
                        visible: page.liveInput
                        color: page.stickMagnitude > .98 ? Theme.warn : Theme.t1
                        text: qsTr("Hand speed %1 cm/s · Right stick %2%")
                            .arg(Number(page.pad.speedCms ?? 0).toFixed(1)).arg(Math.round(100 * page.stickMagnitude))
                    }
                    Hint {
                        visible: page.liveInput && page.pad.timingReady === true
                        text: qsTr("Full stick %1% of the time").arg(page.saturation)
                    }
                    Hint {
                        visible: page.liveInput && page.saturation > 30
                        color: Theme.warn
                        text: qsTr("The right stick often reaches full deflection. Lower mapping sensitivity or raise in-game sensitivity.")
                    }
                }
                Rectangle {
                    id: stick
                    objectName: "controller-panel-right-stick"
                    visible: page.liveInput
                    Layout.preferredWidth: 54
                    Layout.preferredHeight: 54
                    radius: width / 2
                    color: Theme.card3
                    border.color: Theme.stroke2
                    readonly property real xAxis: Math.max(-1, Math.min(1, page.pad.rightX ?? 0))
                    readonly property real yAxis: Math.max(-1, Math.min(1, page.pad.rightY ?? 0))
                    readonly property real travel: width / 2 - 7
                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width - 10; height: 1
                        color: Theme.stroke2
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 1; height: parent.height - 10
                        color: Theme.stroke2
                    }
                    Rectangle {
                        width: 7; height: 7; radius: width / 2
                        x: (stick.width - width) / 2 + stick.travel * stick.xAxis
                        y: (stick.height - height) / 2 + stick.travel * stick.yAxis
                        color: page.stickMagnitude > .98 ? Theme.warn : Theme.ok
                    }
                }
            }
        }

        FeelSection {
            objectName: "controller-panel-calibration"
            label: qsTr("Game calibration")
            visible: page.physicalAim
            VRow {
                id: deadzoneRow
                label: qsTr("Measure game deadzone")
                hint: qsTr("Pick an axis and return to the game. Press Space to save as soon as the camera moves.")
                hintBelow: true
                enabled: page.keyboardEnabled
                FeelSelect {
                    label: deadzoneRow.label
                    placeholder: qsTr("Select")
                    options: [{id: "1", label: qsTr("Horizontal")}, {id: "2", label: qsTr("Vertical")}]
                    onPicked: id => page.input?.armAimTest(Number(id))
                }
            }
            VRow {
                label: qsTr("Calibrate current game")
                hint: qsTr("Face a still scene with visible detail. The test turns the camera automatically and takes about 20 seconds.")
                hintBelow: true
                enabled: page.keyboardEnabled
                ControllerPanelButton { text: qsTr("Start"); onClicked: page.input?.armAimTest(3) }
            }
            Hint { visible: text.length > 0; text: page.input?.aimStatus ?? "" }
            ResponseGraph {
                measured: true
                visible: (page.tune.measuredRates ?? []).length === 9
            }
            ToggleRow {
                visible: Number(page.tune.measuredMax ?? 0) > 0
                label: qsTr("Flick compensation")
                hint: qsTr("Carries forward up to 150 ms of rotation at full stick. The camera may keep turning after the mouse stops.")
                hintBelow: true
                setting: "angleCarry"
            }
        }

        FeelSection {
            objectName: "controller-panel-aim-and-movement"
            label: qsTr("Aiming and movement")
            TuneList {
                model: [
                    {id: "adsScale", label: qsTr("Aim sensitivity"), min: .1, max: 3, step: .05, initial: 1, decimals: 2, unit: "×"},
                    {id: "adsDelayMs", label: qsTr("Aim delay"), max: 300, step: 1, initial: 0, unit: " ms"},
                    {id: "walkScale", label: qsTr("Walk slowly"), min: .2, max: .8, step: .01, initial: .45, scale: 100, unit: "%"},
                    {id: "deadzoneShape", label: qsTr("Square deadzone mix"), max: 1, step: .01, initial: 0, scale: 100, unit: "%"}
                ]
            }
            VRow {
                id: adsRow
                label: qsTr("Aim trigger")
                enabled: page.mouseLook
                FeelSelect {
                    label: adsRow.label
                    options: labels.names.slice(0, 18).map((name, index) => ({id: String(index), label: name}))
                    selected: String(page.tune.adsAction ?? 16)
                    onPicked: id => page.input?.setTuning("adsAction", Number(id))
                }
            }
            VRow {
                id: gyroRow
                visible: !page.xbox
                enabled: page.mouseLook
                label: qsTr("Mouse to gyro")
                FeelSelect {
                    label: gyroRow.label
                    options: [{id: "0", label: qsTr("Close")}, {id: "1", label: qsTr("Always on")}, {id: "2", label: qsTr("While aiming")}]
                    selected: String(page.tune.gyro ?? 0)
                    onPicked: id => page.input?.setTuning("gyro", Number(id))
                }
            }
        }

        FeelSection {
            objectName: "controller-panel-auto-driving"
            label: qsTr("Auto Walking / Driving switch")
            expanded: true
            ToggleRow {
                visible: !page.xbox
                label: qsTr("PS5 Adaptive Trigger auto-detect (e.g. GTA V)")
                hint: qsTr("Automatically switch between Walking and Driving from PS5 trigger resistance signals (requires Trigger Effect enabled on PS5). Manual toggle (%1) always takes priority.").arg(page.input?.driveKeyLabel || "F6")
                hintBelow: true
                setting: "autoDrivingTrigger"
            }
            ToggleRow {
                label: qsTr("Switch layout when entering or exiting a vehicle")
                hint: qsTr("Switches after a delay when you press the key mapped to %1.").arg(labels.names[3])
                hintBelow: true
                setting: "autoDriving"
            }
            TuneSlider {
                setting: "autoDriveMs"
                label: qsTr("Vehicle layout switch delay")
                visible: page.tune.autoDriving === true
                minimum: 200; maximum: 3000; step: 50; initial: 1200; unit: " ms"
            }
        }

        FeelSection {
            objectName: "controller-panel-driving-feel"
            visible: page.driving
            label: qsTr("Driving")
            ToggleRow { label: qsTr("Progressive steering"); setting: "graduatedSteering" }
            TuneList {
                model: [
                    {id: "steeringInitial", label: qsTr("Initial steering"), min: .2, max: .6, step: .01,
                        initial: .4, scale: 100, unit: "%", showWhen: "graduatedSteering"},
                    {id: "steeringFullMs", label: qsTr("Time to full steering"), min: 80, max: 400, step: 5,
                        initial: 240, unit: " ms", showWhen: "graduatedSteering"},
                    {id: "steeringReturnMs", label: qsTr("Steering return time"), min: 30, max: 200, step: 5,
                        initial: 60, unit: " ms", showWhen: "graduatedSteering"},
                    {id: "pedalRiseMs", label: qsTr("Throttle / brake ramp time"), max: 300, step: 5, initial: 0, unit: " ms"}
                ]
            }
            ToggleRow { label: qsTr("Steer with mouse while driving"); setting: "mouseSteering" }
            TuneSlider {
                setting: "mouseSteerGain"
                label: qsTr("Mouse steering sensitivity")
                visible: page.tune.mouseSteering === true
                minimum: .1; maximum: 6; step: .1; initial: 1; decimals: 1; unit: "×"
            }
        }

        FeelSection {
            objectName: "controller-panel-curve"
            label: qsTr("Response curve (expert)")
            VRow {
                id: algorithmRow
                label: qsTr("Aim algorithm")
                enabled: page.input !== null
                FeelSelect {
                    label: algorithmRow.label
                    options: [
                        {id: "physical", label: qsTr("Game curve compensation (recommended)")},
                        {id: "legacy", label: qsTr("Legacy algorithm (compatibility)")}
                    ]
                    selected: page.physicalAim ? "physical" : "legacy"
                    onPicked: id => page.input?.selectAimAlgorithm(id === "physical")
                }
            }
            TuneList {
                model: page.physicalAim ? [
                    {id: "aimFullSpeed", label: qsTr("Speed for full stick"), min: .25, max: 150, step: .25, initial: 25, decimals: 1, unit: " cm/s"},
                    {id: "gameDeadzoneX", label: qsTr("In-game horizontal deadzone"), max: .5, step: .01, initial: .18, scale: 100, unit: "%"},
                    {id: "gameDeadzoneY", label: qsTr("In-game vertical deadzone"), max: .5, step: .01, initial: .18, scale: 100, unit: "%"},
                    {id: "gameCurve", label: qsTr("In-game response curve"), min: 1, max: 3, step: .05, initial: 2, decimals: 2}
                ] : [
                    {id: "turnSpeed", label: qsTr("Full stick speed (800 DPI)"), min: 1000, max: 6000, step: 100, initial: 2400,
                        hint: qsTr("Lower values reach full right-stick deflection sooner.")},
                    {id: "turnBoost", label: qsTr("Fast turn multiplier"), min: 1, max: 6, step: .1, initial: 1, decimals: 1, unit: "×"},
                    {id: "curve", label: qsTr("Aim curve"), min: .3, max: 2.5, step: .05, initial: 1, decimals: 2},
                    {id: "inputDeadzone", label: qsTr("Input deadzone"), max: .1, step: .005, initial: 0, scale: 100, decimals: 1, unit: "%"},
                    {id: "deadzone", label: qsTr("Deadzone compensation"), max: .3, step: .01, initial: .08, scale: 100, unit: "%"},
                    {id: "smoothing", label: qsTr("Smoothing time"), max: 32, step: 1, initial: 0, unit: " ms"}
                ]
            }
            VRow {
                id: fpsRow
                visible: page.physicalAim
                enabled: page.mouseLook
                label: qsTr("Game frame rate")
                FeelSelect {
                    label: fpsRow.label
                    options: [{id: "0", label: qsTr("Auto")}, {id: "30", label: "30 FPS"}, {id: "60", label: "60 FPS"}]
                    selected: String(page.tune.aimFps ?? 0)
                    onPicked: id => page.input?.setTuning("aimFps", Number(id))
                }
            }
            ToggleRow {
                visible: !page.physicalAim
                enabled: page.mouseLook && page.input !== null
                label: qsTr("Carry excess turn")
                setting: "carry"
            }
            ResponseGraph { visible: !page.physicalAim }
            Hint {
                visible: !page.physicalAim
                text: qsTr("Below 1 increases low-speed response. At 1 the curve is linear. Above 1 allows finer adjustments.")
            }
            Hint {
                visible: page.physicalAim
                text: qsTr("In-game sensitivity sets the top turn speed. If available, lower the deadzone, turn off acceleration and select a linear curve. Update the game deadzone and curve in Veyra afterward.")
            }
        }

        ControllerPanelButton {
            objectName: "controller-panel-reset-feel"
            Layout.alignment: Qt.AlignRight
            text: qsTr("Reset mouse tuning")
            enabled: page.input !== null
            ghost: true
            onClicked: page.requestReset()
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: page.advanced
        spacing: 12
        ToggleRow {
            label: qsTr("Reduce latency during keyboard & mouse control")
            setting: "consoleLowLatency"
        }
        VRow {
            label: qsTr("Measure input latency")
            enabled: page.keyboardEnabled
            ControllerPanelButton { text: qsTr("Start"); onClicked: page.input?.armAimTest(4) }
        }
        Hint { visible: text.length > 0; text: page.input?.aimStatus ?? "" }
        Hint {
            visible: page.pad.timingReady === true
            text: qsTr("Last 10 s · Keys P50/P95 %1 ms · Mouse P50/P95 %2 ms · Send interval P95 %3 ms · Full stick %4%")
                .arg(page.pad.keyCount ? Number(page.pad.keyP50).toFixed(1) + "/" + Number(page.pad.keyP95).toFixed(1) : "—")
                .arg(page.pad.mouseCount ? Number(page.pad.mouseP50).toFixed(1) + "/" + Number(page.pad.mouseP95).toFixed(1) : "—")
                .arg(Number(page.pad.sendP95 ?? 0).toFixed(1)).arg(page.saturation)
        }
        VRow {
            label: qsTr("Also forward a controller")
            ControllerPanelButton { text: qsTr("Method"); trailingIcon: "right"; onClicked: page.methodRequested() }
        }
        VRow {
            id: nativeXboxRow
            visible: page.xbox
            label: qsTr("Xbox native keyboard & mouse (experimental)")
            hint: qsTr("Send native keyboard & mouse reports to Xbox (V1 transport only; V2 Enhanced or unsupported titles automatically keep virtual gamepad input).")
            hintBelow: true
            enabled: page.input !== null
            FeelSwitch {
                label: nativeXboxRow.label
                checked: page.input?.nativeXbox === true
                onToggled: on => { if (page.input) page.input.nativeXbox = on }
            }
        }
        VRow {
            id: unlockRow
            label: qsTr("Release shortcut")
            hint: (page.input?.learning ?? -1) < 0 ? (page.input?.feedback ?? "") : ""
            hintBelow: true
            enabled: page.input !== null
            FeelSelect {
                objectName: "controller-panel-unlock-choice"
                label: unlockRow.label
                options: ["Esc", "Ctrl+Alt+Z", "Alt+Q", "F1", "~"].map((name, index) => ({id: String(index), label: name}))
                selected: String(page.tune.unlock ?? 0)
                onPicked: id => page.input?.setTuning("unlock", Number(id))
            }
        }
    }

    QtObject {
        id: dialogs
        readonly property Popup resetConfirm: Popup {
            objectName: "controller-panel-reset-feel-dialog"
            parent: page.Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(340, Math.max(1, (parent?.width ?? 372) - 32))
            padding: 16
            modal: true
            focus: true
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            onOpened: keepSettings.forceActiveFocus()
            background: Rectangle { radius: Theme.rCard; color: Theme.card; border.color: Theme.stroke2 }
            contentItem: ColumnLayout {
                spacing: 12
                Hint { text: qsTr("Reset this profile’s mouse settings?"); color: Theme.t1; font.pixelSize: Theme.fsBody }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    ControllerPanelButton { id: keepSettings; text: qsTr("Cancel"); onClicked: dialogs.resetConfirm.close() }
                    ControllerPanelButton {
                        objectName: "controller-panel-reset-feel-confirm"
                        text: qsTr("OK")
                        primary: true
                        onClicked: {
                            dialogs.resetConfirm.close()
                            page.input?.resetMouseTuning()
                        }
                    }
                }
            }
        }
    }
}
