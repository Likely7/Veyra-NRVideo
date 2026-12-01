import QtQuick
import QtQuick.Layouts

ColumnLayout {
    Layout.fillWidth: true
    spacing: 4
    readonly property var anr: veyra.anrDownload || ({})
    readonly property var rife: veyra.rifeDownload || ({})
    visible: !!anr.active || !!rife.active

    VRow {
        visible: !!parent.anr.active
        label: "ANR FG"
        hint: parent.anr.status || ""
        value: visible ? parent.anr.percent + "%" : ""
        VButton {
            text: qsTr("取消")
            onClicked: veyra.cancelAnrDownload()
        }
    }
    VRow {
        visible: !!parent.rife.active
        label: "RIFE"
        hint: parent.rife.status || ""
        value: visible ? parent.rife.percent + "%" : ""
        VButton {
            text: qsTr("取消")
            onClicked: veyra.cancelRifeDownload()
        }
    }
}
