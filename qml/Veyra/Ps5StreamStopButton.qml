import QtQuick
VButton {
    required property var backend
    signal requestStop()
    objectName: "ps5-end-stream"
    visible: !!backend && !!backend.ps5 && (backend.ps5.canEndStream === true || backend.ps5.ending === true)
    enabled: !!backend && !!backend.ps5 && backend.ps5.ending !== true
    icon: true
    ghost: true
    implicitWidth: 32
    implicitHeight: 32
    iconName: "unlink"
    tip: backend && backend.ps5 && backend.ps5.ending === true ? qsTr("Ending…") : qsTr("End Stream")
    Accessible.role: Accessible.Button
    Accessible.name: tip
    onClicked: requestStop()
}
