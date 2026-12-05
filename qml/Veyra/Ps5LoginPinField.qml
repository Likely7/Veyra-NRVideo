import QtQuick
import QtQuick.Layouts

RowLayout {
    id: field
    required property var backend
    property var prompt: ({})
    property bool active: false
    readonly property string requestId: prompt.requestId || ""
    readonly property string feedback: prompt.pending ? qsTr("Waiting for the PS5 to verify the PIN…")
        : rejected || prompt.submitFailed ? qsTr("Could not submit the PIN. Try again.")
        : prompt.incorrect ? qsTr("Incorrect PIN. Try again.") : ""
    property bool rejected: false
    spacing: 6

    function reset() {
        if (pin) pin.clear()
        rejected = false
    }
    function focusEditor() { if (pin.enabled) pin.forceActiveFocus() }
    function submit() {
        if (!submitButton.enabled) return
        rejected = !backend.ps5SendLoginPin(requestId, pin.text)
        pin.clear()
    }
    onRequestIdChanged: reset()
    onActiveChanged: if (!active) reset()

    Rectangle {
        implicitWidth: 86
        implicitHeight: Theme.ctlHeight
        radius: Theme.rCtl
        color: Theme.card2
        border.color: pin.activeFocus ? Theme.accent : Theme.stroke
        TextInput {
            id: pin
            objectName: "ps5-login-pin-input"
            anchors.fill: parent
            anchors.margins: 6
            horizontalAlignment: TextInput.AlignHCenter
            verticalAlignment: TextInput.AlignVCenter
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
            color: Theme.t1
            echoMode: TextInput.Password
            passwordMaskDelay: 0
            inputMethodHints: Qt.ImhDigitsOnly | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
            validator: RegularExpressionValidator { regularExpression: /^[0-9]{4}$/ }
            enabled: field.active && field.requestId.length > 0 && !field.prompt.pending
            selectByMouse: true
            onTextEdited: field.rejected = false
            onAccepted: field.submit()
        }
    }
    VButton {
        id: submitButton
        objectName: "ps5-login-pin-submit"
        text: qsTr("Submit")
        primary: true
        enabled: pin.enabled && pin.acceptableInput
        onClicked: field.submit()
    }
}
