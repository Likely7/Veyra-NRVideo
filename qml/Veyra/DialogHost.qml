// Dialog routing and scrim. Each dialog owns its own editable content.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: host
    // Compatibility type used by the professional and node views.
    component VTextField: DialogTextField {}
    anchors.fill: parent
    z: 100

    property string dialog: ""
    property var controllerPanel: null
    property bool xboxHostPicker: false
    property bool onboardingActive: false
    readonly property var captureSettings: captureDialogLoader.item
    readonly property bool captureGuideOpen: captureGuideLoader.item ? captureGuideLoader.item.visible : false
    readonly property bool anyModalOpen: dialog !== "" || captureGuideOpen || sharedConfirm.shown || gameSubUpdateConfirm.shown
    property bool pendingGuideOpen: false
    function ensureCaptureLoaded() { captureDialogLoader.keepLoaded = true }
    function openCaptureGuide() {
        captureGuideLoader.keepLoaded = true
        if (captureGuideLoader.item) captureGuideLoader.item.open()
        else pendingGuideOpen = true
    }
    onDialogChanged: {
        if (dialog !== "" && veyra.ps5Input) veyra.ps5Input.releasePs5()
        if (dialog !== "capture") {
            if (legacyCapturePickerLoader.item) legacyCapturePickerLoader.item.close()
        }
    }

    function open(key) {
        if (key !== "xbox") xboxHostPicker = false
        veyra.logUi("ui-dialog", "open " + key + " (was " + (host.dialog || "none") + ")")
        host.dialog = key
        if (key === "save" && saveDialogLoader.item) saveDialogLoader.item.resetForOpen()
        if (key === "manage" && manageDialogLoader.item) {
            manageDialogLoader.item.mode = veyra.nodeMode === 1 ? "node" : "list"
            manageDialogLoader.item.feedback = ""
        }
    }
    function close() { host.dialog = ""; xboxHostPicker = false }
    function openPs5Mapping(xbox = false, page = "", driving = undefined) {
        const captureOnly = dialog === "capture" || (dialog === "xbox" && xboxHostPicker)
            || (dialog === "" && veyra.sourceKind === "capture")
        controllerPanel?.open({platform: xbox ? "xbox" : "ps5", page, driving, captureOnly})
    }
    function pickXboxHost() {
        xboxHostPicker = true
        open("xbox")
    }

    signal startPs5()
    signal startMoonlight()
    signal startXbox()
    signal startScreen()
    signal startScreenCrop()

    Loader {
        id: captureGuideLoader
        property bool keepLoaded: false
        active: keepLoaded || host.dialog === "capture"
        onLoaded: if (host.pendingGuideOpen) { host.pendingGuideOpen = false; item.open() }
        sourceComponent: CaptureGuideDialog { id: captureGuide }
    }

    Loader {
        id: legacyCapturePickerLoader
        active: host.dialog === "capture" || host.onboardingActive
        sourceComponent: CaptureLegacyPicker {
            id: legacyCapturePicker
            formats: visible ? veyra.captureFormats : []
            selectedKey: veyra.captureFormatKey
            onSelected: key => { if (!veyra.captureQueryBusy) veyra.captureFormatKey = key }
        }
    }
    Connections {
        target: veyra
        function onCaptureChanged() { if (veyra.captureQueryBusy && legacyCapturePickerLoader.item) legacyCapturePickerLoader.item.close() }
    }

    // Scrim (M16): the design dims the page behind the dialog, opacity .2s linear.
    // The native video window cannot be dimmed from QML; only the dialog panel is cut
    // out of it (videoCover below), so the picture beside the dialog stays undimmed.
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.55)
        opacity: host.dialog !== "" && !host.onboardingActive ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.d(200) } }
        // A MouseArea, not a passive TapHandler: the click that closes the dialog
        // must not also reach the card or chip underneath.
        MouseArea {
            anchors.fill: parent
            enabled: host.dialog !== "" && !host.onboardingActive
            acceptedButtons: Qt.AllButtons
            onClicked: host.close()
        }
    }
    // For the motion probe: the open dialog's scale.
    property real motionScale: 1

    // One confirmation for every dialog's delete / sign-out (ask() sets its copy
    // and action each time), above the dialogs.
    readonly property alias confirm: sharedConfirm
    VConfirm {
        id: sharedConfirm
        objectName: "dialog-confirm"
        glyph: "trash"
        z: 10
    }

    // --- shared chrome (lazy-loaded on first open to cut startup RAM & boot time) ---

    Loader {
        active: host.dialog === "update"
        sourceComponent: UpdateDialog {
            dialogHost: host
            update: veyra.updates.portable
            exportRunning: veyra.exportRunning
        }
    }
    Connections {
        target: veyra.updates.portable
        function onInstallationReady() { host.open("update") }
    }

    Connections {
        target: veyra.gameSubUpdates
        function onUpdateOffered() {
            if (host.dialog !== "" || host.onboardingActive || sharedConfirm.shown)
                return
            gameSubUpdateConfirm.ask(qsTr("本地化增强插件有更新"),
                qsTr("下载后将在下次打开 Veyra 时生效。播放器和字幕数据库保持不变。"),
                qsTr("下载更新"), () => veyra.gameSubUpdates.download())
        }
    }
    VConfirm {
        id: gameSubUpdateConfirm
        rejectText: qsTr("稍后")
    }

    Loader {
        active: host.dialog === "network"
        sourceComponent: NetworkSourceDialog {
            id: networkDialog
            dialogHost: host
        }
    }

    Loader {
        id: captureDialogLoader
        property bool keepLoaded: false
        active: keepLoaded || host.dialog === "capture" || host.onboardingActive
        sourceComponent: CaptureSourceDialog {
            id: captureDialog
            dialogHost: host
            onboardingActive: host.onboardingActive
            legacyPicker: legacyCapturePickerLoader.item
            onGuideRequested: host.openCaptureGuide()
        }
    }

    Loader {
        active: host.dialog === "ps5"
        sourceComponent: Ps5SourceDialog {
            id: ps5Dialog
            dialogHost: host
        }
    }

    Loader {
        active: host.dialog === "ps5-pin" || !!(veyra.ps5LoginPrompt && veyra.ps5LoginPrompt.requestId && veyra.ps5LoginPrompt.requestId.length > 0)
        sourceComponent: Ps5LoginPinDialog {
            dialogHost: host
            backend: veyra
            inlinePrompt: host.controllerPanel?.inlinePin === true
                && host.controllerPanel.captureOnly === (veyra.ps5LoginPrompt?.controlOnly === true)
        }
    }

    Loader {
        active: host.dialog === "ps5-stop"
        sourceComponent: Ps5StopDialog {
            dialogHost: host
            backend: veyra
        }
    }

    Loader {
        active: host.dialog === "moonlight"
        sourceComponent: PcSourceDialog {
            id: mlDialog
            dialogHost: host
        }
    }

    Loader {
        active: host.dialog === "xbox"
        sourceComponent: XboxSourceDialog {
            id: xbDialog
            dialogHost: host
            chooseForCapture: host.xboxHostPicker
        }
    }

    // --- 屏幕捕获 ---------------------------------------------------------
    Loader {
        active: host.dialog === "screen"
        sourceComponent: DialogLayer {
            id: screenNotice
            dialogHost: host
            objectName: "screen-capture-notice"
            key: "screen"
            title: qsTr("屏幕捕获说明")
            glyph: "monitor"
            dialogWidth: 560
            minimumBodyWidth: 0
            actions: [
                { label: qsTr("继续普通采集") },
                { label: qsTr("打开 Magpie"), primary: true }
            ]
            onActionTriggered: label => {
                if (label === qsTr("打开 Magpie"))
                    Qt.openUrlExternally("https://github.com/SAOG0721/Magpie")
                else if (label === qsTr("继续普通采集"))
                    host.open("screen-viewing")
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 12
                Repeater {
                    model: [
                        qsTr("Veyra 目前由我一人开发和维护，我没有精力继续跟进 PC 游戏捕获和兼容性。"),
                        qsTr("玩 PC 游戏，我强烈推荐上游的 Magpie。它有更多缩放器和画面效果，也更侧重 PC 捕获性能。尤其推荐给玩带反作弊的网游、老游戏或使用模拟器的用户。"),
                        qsTr("Veyra 的屏幕捕获已移除鼠标穿透，仅保留用于观看视频的窗口和显示器采集。")
                    ]
                    delegate: Text {
                        required property string modelData
                        Layout.fillWidth: true
                        text: modelData
                        wrapMode: Text.Wrap
                        color: Theme.t1
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        lineHeight: 1.25
                    }
                }
            }
        }
    }
    Loader {
        active: host.dialog === "screen-viewing"
        sourceComponent: ScreenSourceDialog {
            id: screenDialog
            dialogHost: host
        }
    }

    Loader {
        active: host.dialog === "subtitle"
        sourceComponent: SubtitleSettingsDialog {
            id: subtitleDialog
            dialogHost: host
        }
    }
    Loader {
        active: host.dialog === "translation"
        sourceComponent: LiveTranslationDialog {
            dialogHost: host
        }
    }

    Loader {
        active: host.dialog === "autotune"
        sourceComponent: AutoTuneDialog {
            dialogHost: host
        }
    }

    Loader {
        active: host.dialog === "audio"
        sourceComponent: AudioSettingsDialog {
            dialogHost: host
        }
    }

    Loader {
        id: saveDialogLoader
        active: host.dialog === "save"
        onLoaded: if (host.dialog === "save") item.resetForOpen()
        sourceComponent: SavePresetDialog {
            id: saveDialog
            dialogHost: host
        }
    }

    Loader {
        id: manageDialogLoader
        active: host.dialog === "manage"
        onLoaded: if (host.dialog === "manage") {
            item.mode = veyra.nodeMode === 1 ? "node" : "list"
            item.feedback = ""
        }
        sourceComponent: ManagePresetsDialog {
            id: manageDialog
            dialogHost: host
        }
    }

    // --- small building blocks the design's dialogs use --------------------

}
