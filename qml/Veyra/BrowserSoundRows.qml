// Browser sound follows the captured picture (BrowserSoundDelay.h): the switch, the
// correction for headphones, and what the browser extension is told right now.
import QtQuick

DialogGroup {
    id: rows
    objectName: "browser-sound"
    readonly property bool on: veyra.preferences.browserSoundDelay === true
    property var now: ({ state: "off" })
    function refresh() { now = veyra.browserSoundState() }
    // The slider is continuous while it is dragged.
    function steps(ms) { return Math.round(ms / offset.stepSize) * offset.stepSize }
    onOnChanged: refresh()
    Component.onCompleted: refresh()
    Timer { interval: 500; repeat: true; running: rows.on && rows.visible; triggeredOnStart: true; onTriggered: rows.refresh() }

    VRow {
        label: qsTr("浏览器声音跟随画面延迟")
        hint: qsTr("捕获浏览器窗口时，画面比浏览器里晚，声音却不等。打开后，在播放的标签页点 Veyra 扩展的「让声音跟随画面」，声音会晚同样的时间")
        VSwitch {
            objectName: "browser-sound-switch"
            checked: rows.on
            onToggled: v => veyra.setPreference("browserSoundDelay", v)
        }
    }
    VRow {
        visible: rows.on
        label: qsTr("声音微调")
        hint: qsTr("正值延后声音，负值提前声音。蓝牙耳机本身就慢，往负值调")
        value: String(rows.steps(offset.displayedValue)).padStart(4) + " ms" // one width: the slider stays under the pointer
        VSlider {
            id: offset
            objectName: "browser-sound-offset"
            implicitWidth: 170
            center: true
            from: -500; to: 500; stepSize: 10
            value: veyra.preferences.browserSoundOffsetMs || 0
            resettable: true; defaultValue: 0
            onMoved: ms => veyra.setPreference("browserSoundOffsetMs", rows.steps(ms))
        }
    }
    VRow {
        visible: rows.on
        objectName: "browser-sound-state"
        label: qsTr("现在")
        hint: rows.now.state === "measuring" ? qsTr("正在测量画面延迟")
            : rows.now.state !== "ready" ? qsTr("开始捕获后显示")
            : !rows.now.needed ? qsTr("画面晚 %1 毫秒，不需要延后声音").arg(rows.now.pictureMs)
            : qsTr("画面晚 %1 毫秒，扩展会让声音晚 %2 毫秒").arg(rows.now.pictureMs).arg(rows.now.soundMs)
    }
}
