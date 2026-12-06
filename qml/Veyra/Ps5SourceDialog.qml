// ps5 dialog: source/settings logic is owned by this component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DialogLayer {
    id: ps5Dialog
    objectName: "ps5-dialog"
    key: "ps5"
    glyph: "gamepad"
    title: qsTr("PlayStation Streaming")
    sub: qsTr("PSN Remote / LAN · Credentials encrypted locally")
    readonly property bool psnMode: veyra.ps5.connection === "psn"
    readonly property var psnService: veyra.psn || null
    readonly property var selectedPsnConsole: psnService ? psnService.consoles.find(x => x.id === veyra.ps5.psnDuid) : null
    readonly property bool ps4Selected: psnMode && !!selectedPsnConsole && selectedPsnConsole.ps5 === false
    dialogWidth: 680
    // Shown under the header (DialogLayer), always in view.
    status: veyra.ps5.status || ""
    statusBusy: veyra.ps5.busy === true
    actions: [
        { label: veyra.ps5.active ? qsTr("Disconnect") : qsTr("Cancel") },
        { label: veyra.ps5.active ? qsTr("Apply settings and reconnect") : qsTr("Connect"), primary: true }
    ]
    onActionTriggered: label => {
        if (label === qsTr("Disconnect")) { if (veyra.ps5.canEndStream === true) dialogHost.open("ps5-stop"); else veyra.ps5Cancel(); return }
        if (label === qsTr("Cancel")) { if (veyra.ps5.busy || (psnService && (psnService.busy || psnService.awaitingRedirect))) veyra.ps5Cancel(); else dialogHost.close(); return }
        if (veyra.ps5Connect()) { dialogHost.close(); dialogHost.startPs5() }
    }
    onOpened: {
        callbackUrl.text = ""
        veyra.ps5Load()
    }
    // The 8-digit code stays until a pairing is saved, so a refused attempt can be retried.
    Connections {
        target: veyra
        ignoreUnknownSignals: true
        function onPs5PairSaved() { pairPin.text = "" }
    }
    readonly property var qualities: [{ id: "0", label: "720p · 30 fps" }, { id: "1", label: "720p · 60 fps" }, { id: "2", label: "1080p · 30 fps" }, { id: "3", label: "1080p · 60 fps" }]
    readonly property var bitrates: [5, 10, 15, 20, 30, 50, 80, 100].map((m, i) => ({ id: String(i), label: m + " Mbps" }))

    DialogSection { text: qsTr("Connection Method") }
    DialogGroup {
        VRow {
            label: qsTr("Connection Method")
            VSeg {
                objectName: "ps5-connection-mode"
                options: [{id:"psn",label:qsTr("PSN Remote")}, {id:"local",label:qsTr("LAN")}]
                current: ps5Dialog.psnMode ? "psn" : "local"
                onPicked: id => veyra.ps5Set("connection", id)
            }
        }
    }
    DialogSection { visible: ps5Dialog.psnMode; text: qsTr("PSN Account & Consoles") }
    DialogGroup {
        visible: ps5Dialog.psnMode
        VRow {
            label: !!ps5Dialog.psnService && ps5Dialog.psnService.signedIn ? qsTr("Signed in to PSN") : qsTr("Sign in to PSN")
            hint: qsTr("Sign in to the PSN account used on your console in the browser. Remote Play must be enabled on the console; the same LAN is not required for the first connection.")
            hintBelow: true
            RowLayout {
                spacing: 6
                VButton {
                    objectName: "psn-login"
                    text: qsTr("Sign in to PSN"); ghost: true
                    enabled: !!ps5Dialog.psnService && !ps5Dialog.psnService.busy
                    onClicked: ps5Dialog.psnService.beginLogin()
                }
                VButton {
                    objectName: "psn-sign-out"
                    text: qsTr("Sign Out"); ghost: true
                    visible: !!ps5Dialog.psnService && ps5Dialog.psnService.signedIn
                    enabled: !!ps5Dialog.psnService && !ps5Dialog.psnService.busy
                    onClicked: { callbackUrl.text = ""; ps5Dialog.psnService.signOut() }
                }
                VSpinner { visible: !!ps5Dialog.psnService && ps5Dialog.psnService.busy; Layout.alignment: Qt.AlignVCenter }
            }
        }
        VRow {
            visible: !!ps5Dialog.psnService && ps5Dialog.psnService.awaitingRedirect
            label: qsTr("Sign-in redirect URL")
            hint: qsTr("After signing in, copy the full redirect URL from your browser's address bar and paste it here.")
            hintBelow: true
            RowLayout {
                spacing: 6
                DialogTextField { id: callbackUrl; objectName: "psn-callback-url"; implicitWidth: 280; placeholder: "https://remoteplay.dl.playstation.net/remoteplay/redirect?..." }
                VButton {
                    objectName: "psn-submit-login"
                    text: qsTr("Submit Sign-In Result")
                    enabled: !!ps5Dialog.psnService && !ps5Dialog.psnService.busy && callbackUrl.text.trim().length > 0
                    onClicked: { const url = callbackUrl.text.trim(); callbackUrl.text = ""; ps5Dialog.psnService.completeLogin(url) }
                }
            }
        }
        VRow {
            visible: !!ps5Dialog.psnService && ps5Dialog.psnService.signedIn
            label: qsTr("Remote Console")
            hint: qsTr("PS4 only supports the primary console for this account. Select it and click \"Connect\" — no LAN pairing code needed.")
            hintBelow: true
            RowLayout {
                spacing: 6
                VSelect {
                    objectName: "psn-console"
                    implicitWidth: 240
                    value: ps5Dialog.selectedPsnConsole ? ps5Dialog.selectedPsnConsole.label : qsTr("Select Console")
                    options: ps5Dialog.psnService ? ps5Dialog.psnService.consoles : []
                    onPicked: id => veyra.ps5Set("psnDuid", id)
                }
                VButton {
                    objectName: "psn-refresh"
                    text: qsTr("Refresh"); ghost: true
                    enabled: !!ps5Dialog.psnService && !ps5Dialog.psnService.busy
                    onClicked: ps5Dialog.psnService.refreshConsoles()
                }
            }
        }
        DialogNote { visible: !!ps5Dialog.psnService && ps5Dialog.psnService.status.length > 0; text: ps5Dialog.psnService ? ps5Dialog.psnService.status : "" }
    }

    DialogSection { visible: !ps5Dialog.psnMode; text: qsTr("Host") }
    DialogGroup {
        visible: !ps5Dialog.psnMode
        VRow {
            visible: veyra.ps5Profiles.length > 0
            label: qsTr("Saved host")
            VSelect {
                objectName: "ps5-profile"
                implicitWidth: 220
                value: { const p = veyra.ps5Profiles.find(x => x.id === veyra.ps5.profile); return p ? p.label : qsTr("Choose") }
                options: veyra.ps5Profiles
                onPicked: id => veyra.ps5SelectProfile(id)
            }
        }
        VRow {
            label: qsTr("Host address")
            hint: qsTr("PS5 Settings → Network → Connection Status; if it is not found, enter the IP by hand")
            RowLayout {
                spacing: 6
                DialogTextField { objectName: "ps5-host"; implicitWidth: 170; placeholder: "192.168.1.x"; text: veyra.ps5.host || ""; onEdited: text => veyra.ps5Set("host", text) }
                VSpinner { visible: veyra.ps5.busy === true; Layout.alignment: Qt.AlignVCenter }
                VButton { text: qsTr("Search"); ghost: true; enabled: !veyra.ps5.busy; onClicked: veyra.ps5Scan() }
                VButton { text: qsTr("Wake"); ghost: true; enabled: !veyra.ps5.busy && veyra.ps5.profile.length > 0; onClicked: veyra.ps5Wake() }
            }
        }
    }
    DialogSection { visible: !ps5Dialog.psnMode; text: qsTr("Pair (first time)") }
    DialogGroup {
        visible: !ps5Dialog.psnMode
        VRow {
            label: "PSN Account ID"
            hint: qsTr("Look up the PSN account of the PS5 user you want to pair. Enter the numeric ID or the 8-byte Base64 value here.")
            hintBelow: true
            RowLayout {
                spacing: 6
                DialogTextField { objectName: "ps5-account-id"; implicitWidth: 240; text: veyra.ps5.account || ""; onEdited: text => veyra.ps5Set("account", text) }
                VButton { objectName: "ps5-account-lookup"; text: qsTr("Get Account ID"); ghost: true; onClicked: veyra.ps5OpenAccountChecker() }
            }
        }
        VRow {
            label: qsTr("8-digit pairing code")
            hint: qsTr("PS5 Settings → System → Remote Play → Link Device")
            RowLayout {
                spacing: 6
                DialogTextField { id: pairPin; objectName: "ps5-pair-pin"; implicitWidth: 120; placeholder: "••••••••" }
                VButton { objectName: "ps5-pair"; text: qsTr("Pair and save"); enabled: !veyra.ps5.busy; onClicked: veyra.ps5Pair(pairPin.text) }
            }
        }
        VRow {
            label: qsTr("Remove pairing")
            hint: qsTr("Removes only this host from this PC; you will need to pair again later")
            VButton { text: qsTr("Delete"); ghost: true; enabled: !veyra.ps5.busy && veyra.ps5.profile.length > 0; onClicked: ps5Dialog.dialogHost.confirm.askRemove(qsTr("the pairing with %1").arg(veyra.ps5.host || "PS5"),
                qsTr("You will need a new 8-digit pairing code to connect again."), () => veyra.ps5Forget()) }
        }
    }

    DialogSection { text: qsTr("Streaming (applies on reconnect)") }
    DialogGroup {
        VRow {
            label: qsTr("Resolution and frame rate")
            VSelect { implicitWidth: 170; value: ps5Dialog.qualities[veyra.ps5.quality || 0].label; options: ps5Dialog.qualities; onPicked: id => veyra.ps5Set("quality", Number(id)) }
        }
        VRow {
            label: qsTr("Codec")
            hint: ps5Dialog.ps4Selected ? qsTr("PS4 uses H.264") : qsTr("HDR needs the PS5 to actually output HDR and Windows HDR to be on")
            VSeg {
                objectName: "ps5-codec"
                enabled: !ps5Dialog.ps4Selected
                options: [{ id: "0", label: "H.264" }, { id: "1", label: "H.265" }, { id: "2", label: "H.265 HDR" }]
                current: ps5Dialog.ps4Selected ? "0" : String(veyra.ps5.codec || 0)
                onPicked: id => veyra.ps5Set("codec", Number(id))
            }
        }
        VRow {
            label: qsTr("Requested bitrate")
            hint: qsTr("Bandwidth request sent to the console; the console is not guaranteed to meet it")
            VSelect { implicitWidth: 130; value: ps5Dialog.bitrates[veyra.ps5.bitrate || 0].label; options: ps5Dialog.bitrates; onPicked: id => veyra.ps5Set("bitrate", Number(id)) }
        }
        VRow {
            label: qsTr("Decode")
            VSeg {
                options: [{ id: "0", label: qsTr("Auto") }, { id: "1", label: qsTr("CPU software") }, { id: "2", label: qsTr("D3D12VA hardware") }]
                current: String(veyra.ps5.decode || 0)
                onPicked: id => veyra.ps5Set("decode", Number(id))
            }
        }
        VRow {
            label: qsTr("Sampling")
            hint: qsTr("Fine: restores chroma by position and scales up bicubically; not AI super resolution")
            VSeg {
                options: [{ id: "0", label: qsTr("Compatible") }, { id: "1", label: qsTr("Fine") }]
                current: String(veyra.ps5.sampling === undefined ? 1 : veyra.ps5.sampling)
                onPicked: id => veyra.ps5Set("sampling", Number(id))
            }
        }
        VRow {
            visible: !!veyra.ps5Input
            label: qsTr("Controller control")
            ControllerPanelButton {
                objectName: "controller-panel-ps5-entry"
                text: qsTr("Controller mapping")
                trailingIcon: "chevronRight"
                onClicked: dialogHost.openPs5Mapping()
            }
        }
        VRow {
            label: qsTr("View only")
            hint: qsTr("Do not forward PC controller input to the console")
            VSwitch { checked: veyra.ps5.viewOnly === true; onToggled: checked => veyra.ps5Set("viewOnly", checked) }
        }
        VRow {
            label: qsTr("PC Microphone")
            hint: qsTr("Send PC microphone audio to PS5 voice chat (Ctrl+Alt+Shift+M to toggle mute)")
            VSwitch { objectName: "ps5-mic"; checked: veyra.ps5.mic === true; onToggled: checked => veyra.ps5Set("mic", checked) }
        }
        VRow {
            label: qsTr("Touchpad clicks only")
            hint: qsTr("Forward touchpad clicks and ignore taps and swipes.")
            VSwitch {
                checked: veyra.ps5.touchpadPressOnly === true
                enabled: veyra.ps5.viewOnly !== true
                onToggled: checked => veyra.ps5Set("touchpadPressOnly", checked)
            }
        }
        // The mirror of viewing only: only the pad, the picture from a capture card.
        VRow {
            visible: !ps5Dialog.psnMode && veyra.ps5Control.available === true
            label: qsTr("Picture from a capture card")
            hint: veyra.ps5Control.enabled === true
                  ? qsTr("PS5 controller control is on under Capture card: with the capture card connected, Remote Play carries only the controller")
                  : qsTr("With the PS5 HDMI on a capture card, Remote Play can carry only the controller while the picture comes from the capture card (4K/HDR possible), which also suits re-streaming to a handheld")
            VButton { objectName: "ps5-open-capture"; text: qsTr("Capture card settings"); ghost: true; onClicked: dialogHost.open("capture") }
        }
        VRow {
            label: qsTr("Gyro")
            hint: veyra.ps5.controller ? (veyra.ps5.gyro ? qsTr("Controller supports gyro") : qsTr("Controller has no gyro")) : qsTr("Can be calibrated once the stream and a PC controller are connected")
            VButton { text: veyra.ps5.calibrating ? qsTr("Calibrating…") : qsTr("Calibrate"); ghost: true; onClicked: veyra.ps5Calibrate() }
        }
    }
    readonly property var loginPrompt: veyra.ps5LoginPrompt || ({})
    readonly property bool loginRequested: !!loginPrompt.requestId && !loginPrompt.controlOnly
    DialogSection { visible: ps5Dialog.loginRequested; text: qsTr("Sign-in PIN") }
    DialogGroup {
        visible: ps5Dialog.loginRequested
        VRow {
            label: qsTr("Fill in when the PS5 asks")
            hint: loginPin.feedback || qsTr("Not an 8-digit pairing code")
            Ps5LoginPinField {
                id: loginPin
                backend: veyra
                prompt: ps5Dialog.loginRequested ? ps5Dialog.loginPrompt : ({})
                active: ps5Dialog.shown && ps5Dialog.loginRequested
            }
        }
    }
}
