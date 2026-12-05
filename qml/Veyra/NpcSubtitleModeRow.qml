import QtQuick

VRow {
    id: modeRow
    required property var bridge
    objectName: "npc-subtitle-mode-row"
    label: qsTr("路人字幕匹配")
    hint: bridge.gameSubNpcMode === 1
        ? qsTr("标准补全：确认对话后自动补出紧随的简短回应，对距离较远或音量偏小的路人更宽松。")
        : qsTr("低误报（推荐）：仅在人声清晰时触发，减少杂音误识别，并保留已确认对话的连续补全。")
    value: bridge.shortcuts.toggleNpcMode || ""
    VSeg {
        objectName: "set-gamesub-npc-mode"
        options: [{ id: "0", label: qsTr("低误报") },
                  { id: "1", label: qsTr("标准补全") }]
        current: String(modeRow.bridge.gameSubNpcMode ?? 0)
        onPicked: id => modeRow.bridge.gameSubNpcMode = Number(id)
    }
}
