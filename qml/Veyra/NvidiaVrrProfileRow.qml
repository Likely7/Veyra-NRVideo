import QtQuick
import QtQuick.Layouts

VRow {
    id: row
    property var backend: null
    readonly property bool drsRestartPending:
        (row.backend !== null && row.backend.restartRequired === true)
        || (typeof veyra !== "undefined" && veyra && veyra.nvidiaDrsRestartPending === true)
    objectName: "presentation-gsync-profile"
    visible: backend !== null
    label: qsTr("NVIDIA G-SYNC 配置")
    hintBelow: true
    hint: backend
          ? backend.summary + "\n" + backend.detail
            + (drsRestartPending ? "\n" + qsTr("配置已写入 NVIDIA 驱动，需重启 Veyra 生效") : "")
          : ""
    Flow {
        id: actions
        width: Math.min(row.width, checkButton.implicitWidth
            + (repairButton.visible ? repairButton.implicitWidth + spacing : 0)
            + (restoreButton.visible ? restoreButton.implicitWidth + spacing : 0)
            + (restartButton.visible ? restartButton.implicitWidth + spacing : 0))
        spacing: 6
        VButton {
            id: checkButton
            objectName: "presentation-gsync-check"
            width: Math.min(implicitWidth, row.width)
            text: qsTr("检查")
            enabled: row.backend !== null && !row.backend.busy
            onClicked: row.backend.check()
        }
        VButton {
            id: repairButton
            objectName: "presentation-gsync-repair"
            width: Math.min(implicitWidth, row.width)
            text: qsTr("修复")
            visible: row.backend !== null && row.backend.canRepair
            onClicked: row.backend.repair()
        }
        VButton {
            id: restoreButton
            objectName: "presentation-gsync-restore"
            width: Math.min(implicitWidth, row.width)
            text: qsTr("恢复原设置")
            visible: row.backend !== null && row.backend.canRestore
            ghost: true
            onClicked: row.backend.restore()
        }
        VButton {
            id: restartButton
            objectName: "presentation-gsync-restart"
            width: Math.min(implicitWidth, row.width)
            primary: true
            text: qsTr("立即重启")
            visible: row.drsRestartPending
            onClicked: if (typeof veyra !== "undefined" && veyra && typeof veyra.restartApplication === "function") veyra.restartApplication()
        }
    }
}
