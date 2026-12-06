import QtQuick

VRow {
    id: row
    required property var backend
    required property string namePrefix
    label: qsTr("Dynamic HUD protection")
    hint: qsTr("Detects changing numbers and status bars inside fixed borders · Experimental · Off by default")
    visible: backend.hudAllEffects || backend.fgBackendName !== "xess"
    VSwitch {
        objectName: row.namePrefix + "-dynamic-hud"
        checked: row.backend.dynamicHud
        onToggled: checked => row.backend.dynamicHud = checked
    }
}
