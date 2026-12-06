import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import "Keyboard.js" as K
Rectangle {
    id: seg
    property var options: []      // [{ id, label }]
    property string current: ""
    signal picked(string id)

    implicitWidth: segRow.implicitWidth + 6
    implicitHeight: 30
    radius: Theme.rCtl
    color: Theme.tint(0.05)
    border.width: 1
    border.color: Theme.stroke

    readonly property int currentIndex: {
        for (var i = 0; i < options.length; ++i)
            if (options[i].id === current) return i
        return -1
    }
    // itemAt() is not a notifying call; reading count re-runs this once the Repeater
    // has built its buttons (otherwise it stays null from the first evaluation).
    readonly property Item currentItem: (segRepeater.count > 0 && currentIndex >= 0) ? segRepeater.itemAt(currentIndex) : null

    // Read by the motion probe (G0.5): where the indicator is, and where it is going.
    readonly property real indicatorX: indicator.x
    readonly property real targetX: currentItem ? segRow.x + currentItem.x : 3

    // .seg-ind: one indicator slides under the chosen button (transform and width,
    // .5s --spring), instead of each button lighting its own background.
    Rectangle {
        id: indicator
        visible: seg.currentItem !== null
        x: seg.currentItem ? segRow.x + seg.currentItem.x : 3
        y: 3
        width: seg.currentItem ? seg.currentItem.width : 0
        height: 24
        radius: 7
        color: Theme.light ? Theme.card : Theme.card3
        Behavior on x { NumberAnimation { duration: Theme.d(500); easing.bezierCurve: Theme.spring } }
        Behavior on width { NumberAnimation { duration: Theme.d(500); easing.bezierCurve: Theme.spring } }
        // The drop shadow below is not drawn with software rendering (the
        // default), and card3 alone is 1.02:1 against the group: an outline
        // keeps the chosen option visible either way.
        border.width: 1
        border.color: Theme.light ? Theme.stroke : Theme.stroke2
        // box-shadow 0 1px 0 rgba(255,255,255,.06) inset: the lit top edge.
        Rectangle {
            visible: !Theme.light
            anchors.left: parent.left; anchors.right: parent.right
            anchors.leftMargin: 4; anchors.rightMargin: 4
            height: 1
            color: Qt.rgba(1, 1, 1, 0.06)
        }
    }

    // Skip MultiEffect in software UI mode; use a crisp subtle border instead.
    Loader {
        active: !(typeof vySoftwareUi !== "undefined" && vySoftwareUi)
        anchors.fill: indicator
        sourceComponent: MultiEffect {
            source: indicator
            anchors.fill: parent
            visible: indicator.visible
            shadowEnabled: true
            shadowColor: Qt.rgba(0, 0, 0, 0.35)
            shadowVerticalOffset: 4
            shadowHorizontalOffset: 0
            blurMax: 16
            shadowBlur: 0.625
        }
    }

    RowLayout {
        id: segRow
        anchors.centerIn: parent
        spacing: 0
        Repeater {
            id: segRepeater
            model: seg.options
            delegate: Item {
                required property var modelData
                enabled: modelData.disabled !== true
                opacity: enabled ? 1 : 0.4
                implicitWidth: segContent.implicitWidth + 20
                implicitHeight: 24
                // { id, label, icon? }: the design's list / node toggle carries icons.
                Row {
                    id: segContent
                    anchors.centerIn: parent
                    spacing: 6
                    VIcon {
                        visible: (modelData.icon || "").length > 0
                        anchors.verticalCenter: parent.verticalCenter
                        name: modelData.icon || ""
                        size: 13
                        color: segLabel.color
                    }
                    Text {
                        id: segLabel
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        color: seg.current === modelData.id ? Theme.t1 : Theme.t2
                        Behavior on color { ColorAnimation { duration: Theme.d(200) } }
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        font.weight: Font.Medium
                    }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { enabled: parent.enabled; gesturePolicy: TapHandler.WithinBounds; longPressThreshold: 0; onTapped: seg.picked(modelData.id) }
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checkable: true
                Accessible.checked: seg.current === modelData.id
                Accessible.onPressAction: if (enabled) seg.picked(modelData.id)
            }
        }
    }

    // Keyboard: Tab reaches the group, Left/Right pick the neighbouring enabled
    // option (the window's seek shortcuts wait while it has focus).
    function step(direction) {
        const n = options.length
        if (n === 0) return
        let i = currentIndex < 0 ? (direction > 0 ? -1 : n) : currentIndex
        for (let k = 0; k < n; ++k) {
            i += direction
            if (i < 0 || i >= n) return
            if (options[i].disabled !== true) { picked(options[i].id); return }
        }
    }
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Grouping
    Accessible.name: K.rowLabel(seg)
    Keys.onShortcutOverride: event => {
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) event.accepted = true
    }
    Keys.onLeftPressed: seg.step(-1)
    Keys.onRightPressed: seg.step(1)
    VFocusRing {}
}
