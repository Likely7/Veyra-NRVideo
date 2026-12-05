// CodyKoInABox experimental fork. The official Veyra release is a different build.
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: banner
    objectName: "fork-notice"
    property bool fill: true
    property bool alignCenter: false
    readonly property string noticeText: qsTr("Veyra - CodyKoInABox Edition (experimental). Not an official Veyra release.")

    Layout.fillWidth: fill
    Layout.alignment: alignCenter ? Qt.AlignHCenter : Qt.AlignLeft
    Layout.preferredWidth: fill ? -1 : 440
    implicitWidth: fill ? 200 : 440
    implicitHeight: note.implicitHeight + 16
    radius: 9
    color: Theme.warnGlow
    border.width: 1
    border.color: Qt.rgba(0.961, 0.784, 0.294, 0.45)

    Text {
        id: note
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 8
        text: banner.noticeText
        color: Theme.warn
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        font.weight: Font.DemiBold
        wrapMode: Text.WordWrap
        horizontalAlignment: banner.alignCenter ? Text.AlignHCenter : Text.AlignLeft
    }
}
