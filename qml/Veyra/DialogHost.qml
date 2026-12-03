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
    readonly property alias captureSettings: captureDialog
    readonly property bool captureGuideOpen: captureGuide.visible
    onDialogChanged: {
        if (dialog !== "" && veyra.ps5Input) veyra.ps5Input.releasePs5()
        if (dialog !== "capture") {
            legacyCapturePicker.close()
            captureGuide.close()
        }
    }

    function open(key) {
        if (key !== "xbox") xboxHostPicker = false
        if (key === "save") saveDialog.resetForOpen()
        if (key === "manage") {
            manageDialog.mode = veyra.nodeMode === 1 ? "node" : "list"
            manageDialog.feedback = ""
        }
        veyra.logUi("ui-dialog", "open " + key + " (was " + (host.dialog || "none") + ")")
        host.dialog = key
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

    CaptureGuideDialog { id: captureGuide }

    CaptureLegacyPicker {
        id: legacyCapturePicker
        formats: visible ? veyra.captureFormats : []
        selectedKey: veyra.captureFormatKey
        onSelected: key => { if (!veyra.captureQueryBusy) veyra.captureFormatKey = key }
    }
    Connections {
        target: veyra
        function onCaptureChanged() { if (veyra.captureQueryBusy) legacyCapturePicker.close() }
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

    // --- shared chrome ----------------------------------------------------

    UpdateDialog {
        dialogHost: host
        update: veyra.updates.portable
        exportRunning: veyra.exportRunning
    }
    Connections {
        target: veyra.updates.portable
        function onInstallationReady() { host.open("update") }
    }

    NetworkSourceDialog {
        id: networkDialog
        dialogHost: host
    }

    // --- 采集卡 -----------------------------------------------------------
    // The 1.4.4 capture panel, in the new design: device details and formats are
    // queried asynchronously, only an explicitly chosen audio input is opened,
    // and the choice is remembered for "继续上次采集". Resolution, frame rate and
    // pixel format are three views of that one saved format key.
    CaptureSourceDialog {
        id: captureDialog
        dialogHost: host
        onboardingActive: host.onboardingActive
        legacyPicker: legacyCapturePicker
        onGuideRequested: captureGuide.open()
    }

    // --- PS5 串流 ---------------------------------------------------------
    // The 1.4.4 Remote Play panel: saved pairings are encrypted in the user's
    // %LOCALAPPDATA%\Veyra\remoteplay and shared with 1.4.4.
    Ps5SourceDialog {
        id: ps5Dialog
        dialogHost: host    }

    Ps5LoginPinDialog {
        dialogHost: host
        backend: veyra
        inlinePrompt: host.controllerPanel?.inlinePin === true
            && host.controllerPanel.captureOnly === (veyra.ps5LoginPrompt?.controlOnly === true)
    }

    // --- PC 串流（Sunshine / GameStream） ----------------------------------
    // Hosts, pairing, the host's apps and the stream-core settings. The effect chain is not here: once
    // connected, the picture goes through the software's own pages like any other source.
    PcSourceDialog {
        id: mlDialog
        dialogHost: host
    }

    // --- Xbox 串流（非官方） ---------------------------------------------------
    // Sign in with the Xbox (Microsoft) account on Microsoft's own page via a device code, pick a console,
    // start. The software never sees the password; only a refresh token is kept, encrypted for this user.
    XboxSourceDialog {
        id: xbDialog
        dialogHost: host
        chooseForCapture: host.xboxHostPicker
    }

    // --- 屏幕捕获 ---------------------------------------------------------
    DialogLayer {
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
    ScreenSourceDialog {
        id: screenDialog
        dialogHost: host
    }

    // --- 字幕设置 ---------------------------------------------------------
    SubtitleSettingsDialog {
        id: subtitleDialog
        dialogHost: host
    }
    LiveTranslationDialog {
        dialogHost: host
    }

    // --- 音频设置 ---------------------------------------------------------
    AudioSettingsDialog {
        dialogHost: host
    }

    // --- 另存为预设 -------------------------------------------------------
    // The design lists every part that will be saved before asking for a name, so
    // the user can see what they are about to store.
    SavePresetDialog {
        id: saveDialog
        dialogHost: host
    }

    // --- 管理预设 ---------------------------------------------------------
    ManagePresetsDialog {
        id: manageDialog
        dialogHost: host
    }

    // --- small building blocks the design's dialogs use --------------------

}
