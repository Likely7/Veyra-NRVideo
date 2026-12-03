// Keyboard focus outline for the shared controls. It shows only while the
// control has active focus, which a mouse click on these controls never gives
// (their TapHandlers take no focus), so it appears for Tab navigation only.
import QtQuick

Rectangle {
    anchors.fill: parent
    anchors.margins: -3
    radius: (parent && parent.radius !== undefined ? parent.radius : 6) + 3
    color: "transparent"
    border.width: 2
    border.color: Theme.accent
    visible: parent && parent.activeFocus === true
    z: 100
}
