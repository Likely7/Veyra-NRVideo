import QtQuick
import QtQuick.Layouts

VRow {
    id: row
    required property var backend
    property string namePrefix: "list"
    property bool showHelp: true
    property int lastMode: 1
    readonly property var modes: [
        {id:"6",label:qsTr("Fixed 60→30 (Best for 30 fps Consoles)")},
        {id:"5",label:qsTr("60→30 (Smart compat)")},
        {id:"1",label:qsTr("Auto-Detect Frame Rate")}
    ]
    readonly property int currentMode: {
        const saved = Number(backend?.contentRate || 0)
        if (modes.some(option => Number(option.id) === saved)) return saved
        return saved >= 2 && saved <= 4 ? 1 : 0
    }
    onCurrentModeChanged: if(currentMode!==0)lastMode=currentMode
    Component.onCompleted: if(currentMode!==0)lastMode=currentMode
    label: qsTr("Detect 30 fps Console Games (Deduplicate)")
    hint: {
        if (!showHelp) return ""
        if (currentMode === 1 && backend?.captureHalfRateSuggested)
            return qsTr("Detected a 30 fps console game sent over a 60 fps signal. Switching to 'Fixed 60→30' gives the steadiest FG pacing.")
        return qsTr("Capture cards often send 30 fps console games in a 60 fps signal. Deduplicating first avoids ghosting and halves GPU work: pick 'Fixed 60→30' for locked 30 fps games, 'Smart compat' for 60 fps menus / 30 fps gameplay, or Off for native 60 fps games.")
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
            title: qsTr("Remove duplicate frames")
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
