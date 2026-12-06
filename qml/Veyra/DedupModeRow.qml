import QtQuick
import QtQuick.Layouts

VRow {
    id: row
    required property var backend
    property string namePrefix: "list"
    property bool showHelp: true
    property int lastMode: 1
    readonly property var modes: [
        {id:"6",label:qsTr("固定 60→30（主机 30 帧推荐）")},
        {id:"5",label:qsTr("60→30（智能兼容）")},
        {id:"1",label:qsTr("自动识别帧率")}
    ]
    readonly property int currentMode: {
        const saved = Number(backend?.contentRate || 0)
        if (modes.some(option => Number(option.id) === saved)) return saved
        return saved >= 2 && saved <= 4 ? 1 : 0
    }
    onCurrentModeChanged: if(currentMode!==0)lastMode=currentMode
    Component.onCompleted: if(currentMode!==0)lastMode=currentMode
    label: qsTr("识别 30 帧主机游戏（去除重复帧）")
    hint: {
        if (!showHelp) return ""
        if (currentMode === 1 && backend?.captureHalfRateSuggested)
            return qsTr("检测到主机在用 60 帧信号传输 30 帧游戏。推荐切到「固定 60→30」，补帧节奏最稳。")
        return qsTr("采集卡常以 60 帧传 30 帧主机游戏，先去重再补帧才不鬼影且省一半算力：锁定 30 帧游戏选「固定 60→30」；菜单 60 帧/游玩 30 帧选「智能兼容」；原生 60 帧游戏请关闭。")
    }
    hintBelow: true
    RowLayout {
        spacing: 8
        VSwitch {
            objectName: row.namePrefix+"-dedup-enabled"
            checked: row.currentMode!==0
            onToggled: checked=>row.backend.contentRate=checked?row.lastMode:0
        }
        VSelect {
            objectName: row.namePrefix+"-content-rate"
            implicitWidth: Math.min(220, Math.max(100, row.width - 48))
            title: qsTr("去除重复帧")
            enabled: row.currentMode!==0
            options: row.modes
            value: (row.modes.find(option=>Number(option.id)===(row.currentMode||row.lastMode))||row.modes[2]).label
            onPicked: id=>{
                const mode=Number(id)
                if(row.modes.some(option => option.id === id))row.backend.contentRate=mode
            }
        }
    }
}
