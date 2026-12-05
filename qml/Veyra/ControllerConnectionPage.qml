import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

ColumnLayout {
    id: page

    objectName: "controller-panel-connection-page"
    property var bridge: null
    property var input: null
    property bool xbox: false
    property bool captureOnly: true
    property bool activePage: visible
    property bool pairFormExpanded: false
    property bool pairPending: false
    property bool pairCaptureOnly: true
    property string forgetHost: ""
    property string xboxResyncFeedback: ""
    signal captureSettingsRequested()
    signal streamStarted()

    readonly property var ps5: bridge?.ps5 || ({})
    readonly property var ps5Hosts: bridge?.ps5Profiles || []
    readonly property var ps5Control: bridge?.ps5Control || ({})
    readonly property var xboxControl: bridge?.xboxControl || ({})
    readonly property var xboxModel: bridge?.xbox || null
    readonly property var xboxState: xboxModel?.state || ({})
    readonly property var xboxHosts: xboxModel?.consoles || []
    readonly property var control: xbox ? xboxControl : ps5Control
    readonly property var loginPrompt: bridge?.ps5LoginPrompt || ({})
    readonly property bool captureReady: bridge?.isCapture === true
        && (!bridge.sourceKind || bridge.sourceKind === "capture")
    readonly property bool enabledForCapture: control.enabled === true
    readonly property bool keyboard: xbox
        ? (input?.xboxKeyboardEnabled ?? input?.keyboardEnabled) === true
        : (input?.ps5KeyboardEnabled ?? input?.keyboardEnabled) === true
    readonly property bool captured: xbox ? input?.xboxCaptured === true : input?.ps5Captured === true
    readonly property string platformName: xbox ? "Xbox" : "PS5"
    readonly property string xboxHostId: (captureOnly ? xboxControl.host : "") || xboxState.selected || ""
    readonly property bool paired: xbox ? xboxState.signedIn === true && xboxHostId.length > 0 : ps5Hosts.length > 0
    readonly property string hostName: xbox
        ? (xboxHosts.find(host => host.id === xboxHostId)?.name || xboxState.lastLabel || platformName)
        : (ps5Hosts.find(host => host.id === ps5.profile)?.label || ps5.host || platformName)
    readonly property string nativeState: captureOnly ? control.state || "off"
        : xbox ? xboxState.stream?.state || (xboxState.streaming ? "starting" : "off")
        : ps5.state || (bridge?.ps5VideoActive ? "connected" : ps5.active ? "starting" : "off")
    readonly property string occupation: {
        const xboxPad = ["starting", "retry", "connected"].includes(xboxControl.state)
        const ps5Pad = ["starting", "recovering", "pin", "connected"].includes(ps5Control.state)
        const ps5Stream = ps5.active || ps5.state === "starting"
        if (xbox && (ps5Pad || ps5Stream || xboxControl.state === "ps5"))
            return ps5Pad || xboxControl.state === "ps5" ? "ps5-pad" : "ps5-stream"
        if (!xbox && (xboxPad || xboxState.streaming)) return xboxPad ? "xbox-pad" : "xbox-stream"
        if (captureOnly && xbox && (xboxState.streaming || nativeState === "full")) return "xbox-stream"
        if (captureOnly && !xbox && ps5Stream) return "ps5-stream"
        if (!captureOnly && xbox && xboxPad) return "xbox-pad"
        if (!captureOnly && !xbox && ps5Pad) return "ps5-pad"
        return ""
    }
    readonly property bool connected: nativeState === "connected" || nativeState === "streaming"
    readonly property bool connecting: (xbox ? xboxState.busy : ps5.busy) === true
        || ["starting", "connecting", "retry", "recovering"].includes(nativeState)
    readonly property bool pinRequested: !xbox && !!loginPrompt.requestId
        && (loginPrompt.controlOnly === true) === captureOnly
    readonly property bool showPairForm: !xbox && (!paired || pairFormExpanded)
    readonly property bool pairReady: accountField.text.trim().length > 0
        && addressField.text.trim().length > 0 && /^[0-9]{8}$/.test(pairPin.text)
    readonly property string padName: (captureOnly ? control.pad : xbox ? xboxControl.pad : ps5.pad) || ""
    readonly property bool hasGyro: (captureOnly ? control.gyro : ps5.gyro) === true
    readonly property string liveLayout: input?.driving ? qsTr("Driving") : qsTr("On foot")
    readonly property string profileLabel: !input?.profile || input.profile === "默认" ? qsTr("Default") : input.profile
    readonly property string phase: {
        if (captured) return "captured"
        if (occupation) return "occupied"
        if (pinRequested || nativeState === "pin") return "pin"
        if (connected) return "connected"
        if (connecting) return "connecting"
        if (nativeState === "failed" || nativeState === "ended") return "failed"
        if (xbox && !xboxState.signedIn) return "signin"
        if (!paired || nativeState === "nopair") return xbox ? "host" : "nopair"
        if (captureOnly && !captureReady) return "capture"
        return captureOnly && !enabledForCapture ? "disabled" : "idle"
    }
    readonly property string level: phase === "connected" || phase === "captured" ? "ok"
        : phase === "failed" ? "err" : ["capture", "signin", "nopair", "host", "pin", "occupied"].includes(phase) ? "warn" : "idle"
    readonly property string title: {
        switch (phase) {
        case "captured": return qsTr("Keyboard & mouse active · %1").arg(liveLayout)
        case "occupied": return qsTr("Another stream is using the console")
        case "pin": return qsTr("The PS5 asks for the sign-in PIN")
        case "connected":
            return keyboard ? qsTr("Connected to %1 · Keyboard & mouse").arg(hostName)
                            : qsTr("Connected to %1 · Controller").arg(hostName)
        case "connecting": return qsTr("Connecting to %1…").arg(hostName)
        case "failed": return qsTr("Connection failed")
        case "capture": return qsTr("Capture card not connected")
        case "signin": return qsTr("Not signed in")
        case "host": return qsTr("Select console")
        case "nopair": return qsTr("No paired PS5 yet")
        case "disabled": return qsTr("Controller control is off")
        default: return qsTr("Waiting to connect")
        }
    }
    readonly property string detail: {
        switch (phase) {
        case "occupied": return occupation.startsWith("xbox") ? qsTr("Xbox Remote Play is active") : qsTr("PS5 Remote Play is active")
        case "pin": return qsTr("Enter the PS5 sign-in PIN below. It has four digits.")
        case "connected":
            if (keyboard) return qsTr("Profile: %1 · Layout: %2").arg(profileLabel).arg(liveLayout)
            if (!padName) return qsTr("No controller detected")
            return qsTr("Forwarding: %1").arg(xbox ? padName
                : qsTr("%1 · %2").arg(padName).arg(hasGyro ? qsTr("gyro") : qsTr("no gyro")))
        case "connecting": return operationStatus || qsTr("Waking a console from rest mode takes about 10–30 seconds.")
        case "failed": return operationStatus || qsTr("Check the console and network, then reconnect.")
        case "capture": return qsTr("Connect the capture card before you play. It supplies the picture.")
        case "signin": return qsTr("Sign in to your Xbox (Microsoft) account, then choose a console.")
        case "host": return qsTr("Choose the Xbox to control from the list below.")
        case "nopair": return qsTr("Pair once under Connect to connect directly next time.")
        case "disabled": return qsTr("Send controls through Remote Play while keeping the capture card as the video source.")
        default: return ""
        }
    }
    readonly property string operationStatus: xbox
        ? (captureOnly ? xboxControl.message : xboxState.stream?.message) || xboxState.status || ""
        : (captureOnly ? ps5Control.message : "") || ps5.status || ""
    readonly property var shortcuts: !captured ? [] : [
        { key: input?.unlockLabel || "F1", label: qsTr("Release keyboard & mouse") },
        { key: input?.quickKeyLabel || "F2", label: qsTr("Key reference") },
        { key: input?.driveKeyLabel || "F6", label: qsTr("Switch between on foot and driving") }
    ]
    readonly property string actionLabel: {
        switch (phase) {
        case "occupied": return qsTr("Disconnect it")
        case "connecting": return qsTr("Cancel")
        case "capture": return qsTr("Open capture card")
        case "failed": return qsTr("Reconnect")
        default: return ""
        }
    }
    readonly property string primaryLabel: {
        if (connecting) return qsTr("Connecting…")
        if (phase === "pin") return qsTr("Waiting for sign-in PIN")
        if (xbox && !xboxState.signedIn) return qsTr("Sign in")
        if (xbox && !paired) return qsTr("Select console")
        if (showPairForm) return qsTr("Pair and connect")
        if (captureOnly && enabledForCapture && !captureReady) return qsTr("Open capture card")
        return qsTr("Connect to %1").arg(platformName)
    }
    readonly property bool primaryEnabled: !!bridge && !connecting && !occupation && phase !== "pin"
        && (!xbox || !!xboxModel) && (!xbox || !xboxState.signedIn || paired) && (!showPairForm || pairReady)

    spacing: 12

    function prepare() {
        if (xbox) {
            if (!xboxState.busy && typeof xboxModel?.load === "function") xboxModel.load()
        } else if (!ps5.busy && !ps5.active && ps5.state !== "starting" && typeof bridge?.ps5Load === "function") {
            bridge.ps5Load()
        }
    }

    function connectOrPair() {
        if (!primaryEnabled || connected || captured) return
        if (xbox && !xboxState.signedIn) {
            xboxModel?.signIn()
        } else if (showPairForm) {
            pairPending = true
            pairCaptureOnly = captureOnly
            bridge.ps5Set("account", accountField.text.trim())
            bridge.ps5Set("host", addressField.text.trim())
            bridge.ps5Pair(pairPin.text)
            pairPin.clear()
            if (!ps5.busy) pairPending = false
        } else if (captureOnly && enabledForCapture && !captureReady) {
            captureSettingsRequested()
        } else {
            connectSelected()
        }
    }

    function connectSelected() {
        if (!bridge || occupation) return
        if (captureOnly) {
            if (xbox) {
                if (!xboxHostId) return
                if (xboxControl.host !== xboxHostId || nativeState === "failed") {
                    bridge.xboxControlSet("host", xboxHostId)
                }
                if (!enabledForCapture) bridge.xboxControlSet("enabled", true)
            } else if (enabledForCapture && nativeState === "failed") {
                bridge.ps5ControlRestart()
            } else if (!enabledForCapture) {
                bridge.ps5ControlSet("enabled", true)
            }
        } else if (xbox ? xboxModel?.connectStream() : bridge.ps5Connect()) {
            streamStarted()
        }
    }

    function disconnectOrCancel() {
        if (!bridge) return
        if (xbox ? xboxState.busy : ps5.busy) {
            if (xbox) xboxModel?.cancel()
            else bridge.ps5Cancel()
        } else if (captureOnly) {
            setCaptureOption("enabled", false)
        } else if (xbox) {
            bridge.xboxDisconnect()
        } else {
            bridge.ps5Cancel()
        }
    }

    function performStatusAction() {
        if (phase === "capture") captureSettingsRequested()
        else if (phase === "connecting") disconnectOrCancel()
        else if (phase === "failed") connectSelected()
        else if (phase === "occupied") {
            switch (occupation) {
            case "ps5-pad": bridge.ps5ControlSet("enabled", false); break
            case "ps5-stream": bridge.ps5Cancel(); break
            case "xbox-pad": bridge.xboxControlSet("enabled", false); break
            case "xbox-stream": bridge.xboxDisconnect(); break
            }
        }
    }

    function setCaptureOption(key, on) {
        if (xbox) bridge?.xboxControlSet(key, on)
        else bridge?.ps5ControlSet(key, on)
    }

    function pickXboxHost(id) {
        xboxModel?.select(id)
        if (captureOnly && xboxControl.host !== id) bridge?.xboxControlSet("host", id)
    }

    function scrollToPair() {
        pairFormExpanded = !pairFormExpanded
        if (pairFormExpanded) Qt.callLater(() => accountField.forceActiveFocus())
    }

    Connections {
        target: page.bridge
        ignoreUnknownSignals: true
        function onPs5Changed() {
            if (!page.ps5.busy && page.pairPending) Qt.callLater(() => {
                if (!page.ps5.busy) page.pairPending = false
            })
        }
        function onPs5PairSaved() {
            if (!page.pairPending) return
            page.pairPending = false
            page.pairFormExpanded = false
            if (!page.xbox && page.captureOnly === page.pairCaptureOnly) page.connectSelected()
        }
    }

    onActivePageChanged: {
        if (activePage && pinRequested) Qt.callLater(loginPin.focusEditor)
    }
    onPinRequestedChanged: {
        if (pinRequested && activePage) Qt.callLater(loginPin.focusEditor)
    }

    component PanelToggle: VSwitch {
        property string label: ""
        activeFocusOnTab: visible && enabled
        border.width: activeFocus ? 1 : 0
        border.color: Theme.accent
        Accessible.role: Accessible.CheckBox
        Accessible.name: label
        Accessible.checked: checked
    }

    component PanelText: Text {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    component PanelField: Basic.TextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: Theme.ctlHeight
        color: Theme.t1
        placeholderTextColor: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsBody
        focusPolicy: Qt.StrongFocus
        selectByMouse: true
        background: Rectangle {
            radius: Theme.rCtl
            color: Theme.card3
            border.width: 1
            border.color: parent.activeFocus ? Theme.accent : Theme.stroke2
        }
    }

    component HostChoice: AbstractButton {
        id: hostChoice
        property string subtitle: ""
        property bool selected: false
        property bool online: false

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        padding: 10
        implicitHeight: Math.max(Theme.rowMinHeight, contentItem.implicitHeight + topPadding + bottomPadding)
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Accessible.name: text
        Accessible.description: subtitle
        Keys.onReturnPressed: clicked()
        background: Rectangle {
            radius: Theme.rCtl
            color: hostChoice.selected ? Theme.accentSoft : hostChoice.hovered ? Theme.card3 : Theme.card2
            border.width: hostChoice.activeFocus ? 2 : 1
            border.color: hostChoice.selected || hostChoice.activeFocus ? Theme.accent : Theme.stroke2
        }
        contentItem: RowLayout {
            spacing: 8
            VDot { off: !hostChoice.online }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                PanelText {
                    text: hostChoice.text
                    color: Theme.t1
                    font.pixelSize: Theme.fsBody
                    font.weight: Font.DemiBold
                }
                PanelText {
                    visible: text.length > 0
                    text: hostChoice.subtitle
                }
            }
            VIcon {
                visible: hostChoice.selected
                name: "check"
                color: Theme.accent
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.minimumHeight: Theme.rowMinHeight
        visible: page.captureOnly
        spacing: 10
        PanelText {
            text: page.xbox ? qsTr("Control Xbox with Remote Play") : qsTr("Control the PS5 through Remote Play")
            color: Theme.t1
            font.pixelSize: Theme.fsBody
        }
        PanelToggle {
            objectName: "controller-panel-connection-enabled"
            label: page.xbox ? qsTr("Control Xbox with Remote Play") : qsTr("Control the PS5 through Remote Play")
            checked: page.enabledForCapture
            enabled: !page.occupation
            onToggled: on => page.setCaptureOption("enabled", on)
        }
    }

    PanelText {
        visible: page.captureOnly
        text: qsTr("The capture card supplies video and audio while Remote Play sends controls to the console.")
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: !page.xbox
        spacing: 8

        Repeater {
            model: page.ps5Hosts
            delegate: ColumnLayout {
                id: ps5Host
                required property var modelData
                readonly property bool picked: page.ps5.profile === modelData.id
                Layout.fillWidth: true
                spacing: 6

                HostChoice {
                    objectName: "controller-panel-ps5-host-" + ps5Host.modelData.id
                    text: ps5Host.modelData.name || "PS5"
                    subtitle: ps5Host.modelData.host || ps5Host.modelData.label || ""
                    selected: ps5Host.picked
                    online: selected && page.connected
                    enabled: !page.ps5.busy
                    onClicked: {
                        if (ps5Host.picked) return
                        page.forgetHost = ""
                        page.pairFormExpanded = false
                        page.bridge.ps5SelectProfile(ps5Host.modelData.id)
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: ps5Host.picked
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    ControllerPanelButton {
                        objectName: "controller-panel-ps5-wake"
                        text: qsTr("Wake")
                        enabled: !page.ps5.busy
                        ghost: true
                        onClicked: page.bridge.ps5Wake()
                    }
                    ControllerPanelButton {
                        objectName: "controller-panel-ps5-forget"
                        text: page.forgetHost === ps5Host.modelData.id ? qsTr("Confirm removal") : qsTr("Remove pairing")
                        enabled: !page.ps5.busy
                        onClicked: {
                            if (page.forgetHost === ps5Host.modelData.id) {
                                page.forgetHost = ""
                                page.bridge.ps5Forget()
                            } else {
                                page.forgetHost = ps5Host.modelData.id
                            }
                        }
                    }
                    ControllerPanelButton {
                        visible: page.forgetHost === ps5Host.modelData.id
                        text: qsTr("Cancel")
                        ghost: true
                        onClicked: page.forgetHost = ""
                    }
                }
            }
        }

        ControllerPanelButton {
            objectName: "controller-panel-ps5-add"
            visible: page.paired
            text: page.pairFormExpanded ? qsTr("Hide pairing") : qsTr("Pair a new console")
            onClicked: page.scrollToPair()
        }

        Rectangle {
            objectName: "controller-panel-ps5-pair-form"
            Layout.fillWidth: true
            visible: page.showPairForm
            implicitHeight: pairing.implicitHeight + 24
            radius: Theme.rCard
            color: Theme.card2
            border.width: 1
            border.color: Theme.stroke2

            ColumnLayout {
                id: pairing
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 8

                PanelText { text: qsTr("Pair a new console"); color: Theme.t1; font.pixelSize: Theme.fsH3 }
                PanelText { text: qsTr("%1 · %2").arg("1").arg("Account ID") }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    PanelField {
                        id: accountField
                        objectName: "controller-panel-ps5-account"
                        placeholderText: "Account ID"
                        Accessible.name: "Account ID"
                        enabled: !page.ps5.busy
                    }
                    ControllerPanelButton {
                        objectName: "controller-panel-ps5-account-help"
                        text: qsTr("Get Account ID")
                        maxTextWidth: 106
                        onClicked: page.bridge?.ps5OpenAccountChecker()
                    }
                }
                PanelText {
                    text: qsTr("Look up the PSN account of the PS5 user you want to pair. Enter the numeric ID or the 8-byte Base64 value here.")
                }

                PanelText { text: qsTr("%1 · %2").arg("2").arg(qsTr("Host address")) }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    PanelField {
                        id: addressField
                        objectName: "controller-panel-ps5-address"
                        placeholderText: "192.168.1.x"
                        Accessible.name: qsTr("Host address")
                        enabled: !page.ps5.busy
                    }
                    ControllerPanelButton {
                        objectName: "controller-panel-ps5-scan"
                        text: qsTr("Search")
                        enabled: !page.ps5.busy
                        onClicked: page.bridge?.ps5Scan()
                    }
                }
                PanelText { text: qsTr("PS5 Settings → Network → Connection Status; if it is not found, enter the IP by hand") }
                Flow {
                    Layout.fillWidth: true
                    spacing: 5
                    Repeater {
                        model: page.ps5.discoveredHosts || []
                        delegate: ControllerPanelButton {
                            required property string modelData
                            text: modelData
                            onClicked: addressField.text = modelData
                        }
                    }
                }

                PanelText { text: qsTr("%1 · %2").arg("3").arg(qsTr("8-digit pairing code")) }
                PanelField {
                    id: pairPin
                    objectName: "controller-panel-ps5-pair-pin"
                    placeholderText: "••••••••"
                    Accessible.name: qsTr("8-digit pairing code")
                    enabled: !page.ps5.busy
                    echoMode: TextInput.Password
                    passwordMaskDelay: 0
                    maximumLength: 8
                    inputMethodHints: Qt.ImhDigitsOnly | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                    validator: RegularExpressionValidator { regularExpression: /^[0-9]{0,8}$/ }
                    onAccepted: page.connectOrPair()
                }
                PanelText { text: qsTr("PS5 Settings → System → Remote Play → Link Device") }
                PanelText {
                    visible: text.length > 0
                    text: page.ps5.status || ""
                    color: Theme.warn
                }
            }
        }

        PanelText {
            visible: page.pinRequested
            text: qsTr("Sign-in PIN")
            color: Theme.t1
            font.pixelSize: Theme.fsBody
        }
        Ps5LoginPinField {
            id: loginPin
            objectName: "controller-panel-ps5-login-pin"
            visible: page.pinRequested
            backend: page.bridge
            prompt: page.pinRequested ? page.loginPrompt : ({})
            active: page.activePage && page.pinRequested
        }
        PanelText {
            visible: page.pinRequested
            text: loginPin.feedback || qsTr("Enter it when the PS5 asks; not the 8-digit pairing code")
            color: loginPin.feedback ? Theme.warn : Theme.t2
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: page.xbox
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: Theme.rowMinHeight
            PanelText {
                text: page.xboxState.signedIn ? qsTr("Signed in") : qsTr("Not signed in")
                color: Theme.t1
                font.pixelSize: Theme.fsBody
            }
            ControllerPanelButton {
                objectName: "controller-panel-xbox-account-action"
                visible: page.xboxState.signedIn === true
                text: qsTr("Sign out")
                enabled: !!page.xboxModel && !page.xboxState.busy
                ghost: true
                onClicked: page.xboxModel.signOut()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            visible: !!page.xboxState.code
            implicitHeight: codeBox.implicitHeight + 24
            radius: Theme.rCard
            color: Theme.accentSoft
            border.width: 1
            border.color: Theme.accent

            ColumnLayout {
                id: codeBox
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 6

                PanelText {
                    text: qsTr("Open %1 and enter the sign-in code below.").arg(page.xboxState.verificationUri || "https://www.microsoft.com/link")
                }
                PanelText {
                    objectName: "controller-panel-xbox-code"
                    text: page.xboxState.code || ""
                    color: Theme.t1
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.fsH3
                }
                ControllerPanelButton {
                    text: qsTr("Open the sign-in page in the browser")
                    onClicked: page.xboxModel?.openSignInPage()
                }
            }
        }

        Repeater {
            model: page.xboxState.signedIn ? page.xboxHosts : []
            delegate: HostChoice {
                required property var modelData
                objectName: "controller-panel-xbox-host-" + modelData.id
                text: modelData.name || "Xbox"
                subtitle: qsTr("%1 · %2").arg(modelData.type || "").arg(modelData.power || "")
                selected: page.xboxHostId === modelData.id
                online: selected && page.connected
                enabled: !page.xboxState.busy
                onClicked: page.pickXboxHost(modelData.id)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: page.xboxState.signedIn === true
            PanelText { text: qsTr("The console must be signed in with the same account, with remote features enabled under Settings → Devices & connections → Remote features") }
            ControllerPanelButton {
                objectName: "controller-panel-xbox-refresh"
                text: qsTr("Refresh")
                enabled: !page.xboxState.busy
                onClicked: page.xboxModel?.refresh()
            }
        }
        PanelText {
            visible: text.length > 0
            text: page.xboxState.status || ""
            color: page.phase === "failed" ? Theme.warn : Theme.t2
        }
        PanelText {
            objectName: "controller-panel-xbox-kbm-hint"
            text: qsTr("Turn off any physical controller linked directly to the Xbox before using keyboard & mouse (no controller is needed on PC). If a game doesn't respond, click \"Re-mount controller\" after connecting.")
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.minimumHeight: Theme.rowMinHeight
        visible: page.captureOnly && page.enabledForCapture
        spacing: 10

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 4
            PanelText {
                text: qsTr("Forward the controller in the background")
                color: Theme.t1
                font.pixelSize: Theme.fsBody
            }
            PanelText { text: qsTr("The controller still controls the console when you switch away from Veyra.") }
        }
        PanelToggle {
            objectName: "controller-panel-connection-background"
            label: qsTr("Forward the controller in the background")
            checked: page.control.background === true
            onToggled: on => page.setCaptureOption("background", on)
        }
    }

    VAccordion {
        id: keepalive
        Layout.fillWidth: true
        visible: page.captureOnly && page.enabledForCapture
        enabledSwitch: false
        compactHeader: true
        title: qsTr("Why is a 720p stream still coming in?")
        glyph: "gamepad"

        PanelText {
            text: page.xbox ? qsTr("Veyra discards the Xbox 720p keepalive stream. The capture card supplies the video and audio.")
                 : qsTr("PS5 still sends a 720p 30fps keep-alive video at about 5 Mbps, discarded on arrival. PS5 allows only one Remote Play connection at a time. Select an Audio input above when streaming again.")
        }
    }

    PanelText {
        objectName: "controller-panel-xbox-resync-feedback"
        visible: page.xbox && page.connected && page.xboxResyncFeedback.length > 0
        text: page.xboxResyncFeedback
        color: Theme.accent
    }

    RowLayout {
        Layout.fillWidth: true
        visible: page.connected
        spacing: 8
        Item { Layout.fillWidth: true }
        ControllerPanelButton {
            objectName: "controller-panel-xbox-resync"
            visible: page.xbox && page.connected
            ghost: true
            text: qsTr("Re-mount controller")
            onClicked: {
                if (page.bridge?.resyncXboxGamepad && page.bridge.resyncXboxGamepad()) {
                    page.xboxResyncFeedback = qsTr("Virtual controller re-mounted to Xbox; active in ~0.5 s")
                }
            }
        }
        ControllerPanelButton {
            objectName: "controller-panel-connection-disconnect"
            visible: page.connected
            text: qsTr("Disconnect")
            onClicked: {
                page.xboxResyncFeedback = ""
                page.disconnectOrCancel()
            }
        }
    }
}
