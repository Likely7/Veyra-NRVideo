import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DialogLayer {
    id: stopDialog
    required property var backend
    objectName: "ps5-stop-dialog"
    key: "ps5-stop"
    title: qsTr("End PlayStation Stream")
    sub: qsTr("Choose what should happen to the console after disconnecting.")
    glyph: "gamepad"
    dialogWidth: 460
    minimumBodyWidth: 0
    actions: []
    function end(standby) {
        if (backend.ps5EndStream(standby)) dialogHost.close()
    }
    DialogNote {
        text: backend.ps5 && backend.ps5.ending ? qsTr("Ending stream…") : (backend.ps5 && backend.ps5.endMessage) || ""
        visible: text.length > 0
    }
    VButton {
        objectName: "ps5-stop-keep-on"
        Layout.fillWidth: true; Layout.topMargin: 8
        text: qsTr("Disconnect only (keep console on)")
        enabled: !!backend.ps5 && backend.ps5.canEndStream === true && backend.ps5.ending !== true
        onClicked: stopDialog.end(false)
    }
    VButton {
        objectName: "ps5-stop-standby"
        Layout.fillWidth: true; Layout.topMargin: 8
        text: qsTr("Put Console in Rest Mode & Disconnect")
        enabled: !!backend.ps5 && backend.ps5.canStandby === true && backend.ps5.ending !== true
        onClicked: stopDialog.end(true)
    }
    DialogNote {
        visible: !backend.ps5 || (backend.ps5.canStandby !== true && backend.ps5.ending !== true)
        text: qsTr("A rest mode request can only be sent to the console after the stream connection is established.")
    }
    RowLayout {
        Layout.fillWidth: true; Layout.topMargin: 12
        Item { Layout.fillWidth: true }
        VButton { objectName: "ps5-stop-cancel"; text: qsTr("Continue Stream"); ghost: true; onClicked: dialogHost.close() }
    }
}
