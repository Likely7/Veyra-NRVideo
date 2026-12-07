import QtQuick

VRow {
    id: modeRow
    required property var bridge
    readonly property int npcMode: bridge.gameSubNpcMode ?? 1
    objectName: "npc-subtitle-mode-row"
    label: qsTr("路人字幕匹配")
    hint: npcMode === 1
        ? qsTr("标准：较容易显示小音量的对话，确认对话后可补出简短回应。")
        : qsTr("低误报：声音较弱时更谨慎地显示字幕，确认对话后仍可补出简短回应。")
    value: bridge.shortcuts.toggleNpcMode || ""
    VSeg {
        objectName: "set-gamesub-npc-mode"
        options: [{ id: "1", label: qsTr("标准") },
                  { id: "0", label: qsTr("低误报") }]
        current: String(modeRow.npcMode)
        onPicked: id => modeRow.bridge.gameSubNpcMode = Number(id)
    }
}
