// The stream's own numbers (Ctrl+Alt+Shift+S while streaming): what the host and the network contribute
// before the picture reaches the effect chain, plus the actual submission rate on PS5.
// A value the stream has not measured yet shows as a dash.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: hud
    objectName: "stream-hud"
    property var player: veyra
    readonly property var ml: player.moonlight
    readonly property var xb: player.xbox
    readonly property bool xboxOn: !!xb && xb.state.streaming === true
    readonly property bool pcOn: !!ml && ml.state.streaming === true
    readonly property bool ps5On: player.ps5VideoActive === true && !xboxOn && !pcOn
    readonly property bool consoleOn: xboxOn || ps5On
    property var ps5Sample: ({})
    readonly property var s: xboxOn ? (xb.state.stream || ({}))
                                    : pcOn ? (ml.state.stream || ({})) : ps5On ? ps5Sample : ({})
    readonly property bool shown: (consoleOn || pcOn) && player.moonlightStatsVisible
    // Cut out of the native video window like the dialogs, so it is readable over the picture.
    readonly property bool videoCover: true
    property real coverRadius: 10

    function ms(v) { return v > 0 ? v.toFixed(1) + " ms" : "—" }
    function num(v) { return v > 0 ? v.toFixed(1) : "—" }

    visible: shown
    onShownChanged: if (!shown) ps5Sample = ({})
    onPs5OnChanged: if (!ps5On) ps5Sample = ({})
    Timer {
        interval: 1000
        repeat: true
        running: hud.visible && hud.ps5On
        triggeredOnStart: true
        onTriggered: hud.ps5Sample = hud.player.ps5StreamStatistics()
    }
    width: col.implicitWidth + 28
    height: col.implicitHeight + 24
    radius: 10
    color: Qt.rgba(0.04, 0.04, 0.05, 0.86)
    border.width: 1
    border.color: Theme.stroke2
    ColumnLayout {
        id: col
        anchors.centerIn: parent
        spacing: 4
        Text {
            objectName: "stream-hud-format"
            text: (hud.xboxOn ? "Xbox" : hud.ps5On ? "PS5" : "PC")
                + (s.width > 0 ? " · " + s.width + "×" + s.height : "")
                + (s.codec ? " · " + s.codec : "") + (s.hdr ? " HDR" : "")
                + ((!hud.ps5On || s.decodeConfirmed) ? " · " + (s.hardware ? qsTr("Hardware decoding") : qsTr("Software decoding")) : "")
                + (hud.xboxOn && s.transport ? (s.transport === 2 ? " · V2" : " · V1") : "")
                + (hud.xboxOn && s.tier !== undefined ? " · " + (s.tier === 2 ? qsTr("HQ") : s.tier === 0 ? qsTr("720p") : qsTr("1080p")) : "")
            color: Theme.t1
            font.family: Theme.fontMono
            font.pixelSize: 12
            font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
        }
        Text {
            visible: !hud.consoleOn
            text: qsTr("Host ") + hud.ms(s.hostMs) + qsTr("  ·  round trip ") + hud.ms(s.rttMs) + qsTr("  ·  received ") + hud.ms(s.receiveMs)
                + qsTr("  ·  queued ") + hud.ms(s.queueMs) + qsTr("  ·  decode ") + hud.ms(s.decodeMs)
                + qsTr("  ·  bitrate ") + (s.videoMbps > 0 ? s.videoMbps.toFixed(1) + " Mbps" : "—")
            color: Theme.t2
            font.family: Theme.fontMono
            font.pixelSize: 11
        }
        Text {
            visible: hud.xboxOn
            text: qsTr("Round trip ") + hud.ms(s.rttMs) + qsTr("  ·  decode ") + hud.ms(s.decodeMs) + qsTr("  ·  bitrate ") + (s.videoMbps > 0 ? s.videoMbps.toFixed(1) + " Mbps" : "—")
            color: Theme.t2
            font.family: Theme.fontMono
            font.pixelSize: 11
        }
        Text {
            objectName: "stream-hud-ps5-bitrate"
            visible: hud.ps5On
            text: qsTr("Decode") + " " + hud.ms(s.decodeMs)
                + qsTr("  ·  bitrate ") + (s.videoMbps > 0 ? s.videoMbps.toFixed(1) + " Mbps" : "—")
                + "  ·  " + qsTr("Requested bitrate") + " " + (s.requestedMbps > 0 ? s.requestedMbps.toFixed(0) + " Mbps" : "—")
            color: Theme.t2
            font.family: Theme.fontMono
            font.pixelSize: 11
        }
        Text {
            objectName: "stream-hud-ps5-packets"
            visible: hud.ps5On
            text: qsTr("Receive window: %1 packets").arg(s.packets === undefined ? "—" : s.packets)
                + "  ·  " + qsTr("Lost %1").arg(s.lost === undefined ? "—" : s.lost)
            color: (s.lost || 0) > 0 ? Theme.warn : Theme.t2
            font.family: Theme.fontMono
            font.pixelSize: 11
        }
        Text {
            objectName: "stream-hud-rates"
            text: hud.ps5On
                ? qsTr("Received ") + hud.num(s.receivedFps) + qsTr(" / decoded ") + hud.num(s.decodedFps)
                  + " / " + qsTr("Submit") + " " + hud.num(s.submitFps) + qsTr(" fps  ·  dropped ") + (s.dropped || 0)
                : hud.xboxOn
                ? qsTr("Received ") + hud.num(s.receivedFps) + qsTr(" / decoded ") + hud.num(s.decodedFps) + qsTr(" fps  ·  dropped ") + (s.dropped || 0)
                  + (s.transport === 1
                      ? qsTr("  ·  NACK recovered ") + (s.recovered || 0) + qsTr("  ·  whole-frame drops ") + (s.incompleteDrops || 0)
                      : qsTr("  ·  keyframe requests ") + (s.keyframes || 0))
                : qsTr("Received ") + hud.num(s.receivedFps) + qsTr(" / decoded ") + hud.num(s.decodedFps) + qsTr(" fps  ·  packets ") + (s.packets || 0)
                  + qsTr("  ·  FEC recovered ") + (s.recovered || 0) + qsTr("  ·  unrecovered ") + (s.lost || 0) + qsTr("  ·  dropped ") + (s.dropped || 0)
            color: (s.lost || 0) > 0 ? Theme.warn : Theme.t2
            font.family: Theme.fontMono
            font.pixelSize: 11
        }
        Text {
            objectName: "stream-hud-ps5-mic"
            visible: hud.ps5On && !!hud.player.ps5 && hud.player.ps5.mic === true
            text: (hud.player.ps5 && hud.player.ps5.micMuted ? qsTr("Microphone muted") : qsTr("Microphone on")) + " · Ctrl+Alt+Shift+M"
            color: hud.player.ps5 && hud.player.ps5.micMuted ? Theme.warn : Theme.ok
            font.family: Theme.fontUi
            font.pixelSize: 11
        }
        Text {
            text: hud.consoleOn ? qsTr("Ctrl+Alt+Shift+S to hide") :
                  hud.player.moonlightCaptured ? qsTr("Keyboard and mouse handed to the host · Ctrl+Alt+Shift+Z releases · +Q disconnects") : qsTr("Keyboard and mouse not captured · click the picture to capture")
            color: !hud.consoleOn && hud.player.moonlightCaptured ? Theme.ok : Theme.t3
            font.family: Theme.fontUi
            font.pixelSize: 11
        }
    }
}
