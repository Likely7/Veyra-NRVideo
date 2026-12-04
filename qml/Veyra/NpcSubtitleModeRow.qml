import QtQuick

VRow {
    id: modeRow
    required property var bridge
    objectName: "npc-subtitle-mode-row"
    label: qsTr("路人字幕匹配")
    hint: bridge.gameSubNpcMode === 1
        ? qsTr("标准补全：按已确认的对话补出短回应，较宽松地接纳小音量对话。")
        : qsTr("低误报：保留会话补全，声音较弱时更谨慎地触发字幕。")
    value: bridge.shortcuts.toggleNpcMode || ""
    VSeg {
        objectName: "set-gamesub-npc-mode"
        options: [{ id: "0", label: qsTr("低误报") },
                  { id: "1", label: qsTr("标准补全") }]
        current: String(modeRow.bridge.gameSubNpcMode ?? 0)
        onPicked: id => modeRow.bridge.gameSubNpcMode = Number(id)
    }
}
