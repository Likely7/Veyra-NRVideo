import QtQuick
import QtQuick.Layouts

DialogLayer {
    id: panel
    required property var backend
    readonly property var prompt: backend.ps5LoginPrompt || ({})
    readonly property string requestId: prompt.requestId || ""
    property string offeredRequestId: ""
    property bool inlinePrompt: false
    objectName: "ps5-login-pin-dialog"
    key: "ps5-pin"
    title: qsTr("PlayStation requires a login PIN")
    sub: qsTr("Please enter the console's 4-digit login PIN.")
    glyph: "gamepad"
    dialogWidth: 400
    minimumBodyWidth: 0
    actions: []

    function cancelConnection() {
        if (!requestId.length) { dialogHost.close(); return }
        if (typeof backend.ps5CancelLoginPin === "function") backend.ps5CancelLoginPin(requestId)
        entry.reset()
        dialogHost.close()
    }

    function refreshPrompt() {
        if (inlinePrompt) {
            if (shown) dialogHost.close()
            return
        }
        if (!requestId.length) {
            if (shown) dialogHost.close()
            return
        }
        if (!dialogHost.dialog.length && !dialogHost.onboardingActive && !prompt.pending && offeredRequestId !== requestId) {
            offeredRequestId = requestId
            dialogHost.open(key)
        }
        if (shown) {
            offeredRequestId = requestId
            entry.focusEditor()
        }
    }
    onRequestIdChanged: Qt.callLater(refreshPrompt)
    onInlinePromptChanged: Qt.callLater(refreshPrompt)
    Component.onCompleted: Qt.callLater(refreshPrompt)
    Connections {
        target: panel.dialogHost
        function onDialogChanged() { Qt.callLater(panel.refreshPrompt) }
        function onOnboardingActiveChanged() { Qt.callLater(panel.refreshPrompt) }
    }

    Ps5LoginPinField {
        id: entry
        Layout.alignment: Qt.AlignHCenter
        backend: panel.backend
        prompt: panel.prompt
        active: panel.shown
    }
    DialogNote { visible: entry.feedback.length > 0; text: entry.feedback }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 8
        visible: typeof panel.backend.ps5CancelLoginPin === "function"
        Item { Layout.fillWidth: true }
        VButton {
            objectName: "ps5-login-pin-cancel"
            text: qsTr("Cancel Connection")
            ghost: true
            onClicked: panel.cancelConnection()
        }
    }
}
