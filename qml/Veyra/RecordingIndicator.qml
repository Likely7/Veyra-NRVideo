import QtQuick
import QtQuick.Window

Window {
    id: pill
    objectName: "recording-indicator"
    required property Window owner
    required property bool paused
    required property string elapsed
    property bool interactive: true
    signal pauseRequested(bool pause)
    signal offsetCommitted(int dx, int dy)

    transientParent: owner
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    width: content.implicitWidth + 22
    height: 40
    property point offset: Qt.point(0, 0)
    function position(span, delta) {
        return Math.max(0, Math.min(span, Math.round(span / 2 + delta)))
    }
    x: owner.x + position(owner.width - width, offset.x)
    y: owner.y + position(owner.height - height, offset.y)

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: "#ef15181e"
        border.color: hit.containsMouse ? "#95ffffff" : "#42ffffff"
        Accessible.role: Accessible.Button
        Accessible.name: pill.paused ? qsTr("继续录制") : qsTr("暂停录制")
        Accessible.description: pill.elapsed
        Accessible.onPressAction: if (pill.interactive) pill.pauseRequested(!pill.paused)

        Row {
            id: content
            anchors.verticalCenter: parent.verticalCenter
            x: 15
            spacing: 10
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 9; height: 9; radius: 5
                color: "#ff5265"
                visible: !pill.paused
                Rectangle {
                    anchors.centerIn: parent
                    width: 17; height: 17; radius: 9
                    color: "#35ff5265"
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: pill.paused
                text: qsTr("已暂停")
                font.family: Theme.fontUi
                font.pixelSize: 12
                font.weight: Font.Medium
                color: "#ffce77"
            }
            Text {
                objectName: "recording-indicator-time"
                anchors.verticalCenter: parent.verticalCenter
                text: pill.elapsed
                font.family: Theme.fontMono
                font.pixelSize: 17
                font.bold: true
                color: "#ffffff"
            }
            Rectangle {
                width: 28; height: 28; radius: 14
                color: hit.pressed ? "#55ffffff" : hit.containsMouse ? "#38ffffff" : "#20ffffff"
                VIcon {
                    anchors.centerIn: parent
                    name: pill.paused ? "play" : "pause"
                    filled: true
                    size: 17
                    color: pill.paused ? "#ffce77" : "#ffffff"
                }
            }
        }
        // Drag away from the centre without toggling pause on release.
        MouseArea {
            id: hit
            anchors.fill: parent
            enabled: pill.interactive
            hoverEnabled: true
            cursorShape: moving ? Qt.ClosedHandCursor : Qt.PointingHandCursor
            property bool moving: false
            property point origin
            property point initial
            onPressed: mouse => {
                moving = false
                origin = mapToGlobal(mouse.x, mouse.y)
                initial = pill.offset
            }
            onPositionChanged: mouse => {
                if (!pressed) return
                const p = mapToGlobal(mouse.x, mouse.y)
                const dx = p.x - origin.x, dy = p.y - origin.y
                if (!moving && Math.abs(dx) + Math.abs(dy) < Qt.styleHints.startDragDistance) return
                moving = true
                pill.offset = Qt.point(initial.x + dx, initial.y + dy)
            }
            onReleased: mouse => {
                if (moving) pill.offsetCommitted(Math.round(pill.offset.x), Math.round(pill.offset.y))
                else if (containsMouse) pill.pauseRequested(!pill.paused)
                moving = false
            }
            onCanceled: moving = false
        }
    }
}
