// A confirmation in the app's own dialog chrome (DialogHost's DLayer look):
// scrim, #dialog card with radius 16, glyph + title, body, Cancel / OK.
// Replaces the platform Dialog whose white title bar and OK/Cancel buttons did
// not belong to this design.
import QtQuick
import QtQuick.Layouts
import "Keyboard.js" as K

Item {
    id: box
    anchors.fill: parent
    z: 50
    property string title: ""
    property string text: ""
    property string glyph: "info"
    property string acceptText: qsTr("OK")
    property bool acceptEnabled: true
    property string rejectText: qsTr("Cancel")
    property bool shown: false
    // Wider cards and custom content (the design's list / node comparison) go
    // between the text and the buttons.
    property int cardWidth: 440
    property string acceptIcon: ""
    default property alias extra: extraCol.data
    signal accepted()
    signal rejected()
    // One-off confirmations of a destructive action (delete, reset): ask() sets
    // the copy and runs `action` only when the user accepts.
    property var pendingAction: null
    function ask(titleText, bodyText, acceptLabel, action) {
        title = titleText
        text = bodyText || ""
        acceptText = acceptLabel || qsTr("OK")
        pendingAction = action || null
        open()
    }
    // The shared copy for deleting or resetting a layer or node (no undo).
    function askRemove(name, bodyText, action) {
        ask(qsTr("Delete %1?").arg(name), bodyText, qsTr("Delete"), action)
    }
    function askReset(name, action) {
        ask(qsTr("Restore the defaults of %1?").arg(name), qsTr("Your current adjustments will be replaced. This cannot be undone."), qsTr("Reset to default"), action)
    }
    function accept() {
        const action = pendingAction
        close()
        accepted()
        if (action) action()
    }
    function reject() {
        close()
        rejected()
    }
    // Take focus so Esc reaches this box instead of the window's shortcuts, and
    // give it back to whatever had it (a dialog behind, a focused button) on close.
    property Item focusBefore: null
    function open() {
        focusBefore = box.Window.activeFocusItem
        shown = true
        box.forceActiveFocus()
    }
    function close() {
        const hadFocus = K.contains(box, box.Window.activeFocusItem)
        pendingAction = null
        shown = false
        if (hadFocus) K.restoreFocus(focusBefore, box.Window.window ? box.Window.window.contentItem : null)
        focusBefore = null
    }
    // Visible from the moment it opens, not one frame into the fade: Qt gives no
    // focus to a hidden item, and open() takes focus straight away.
    visible: shown || scrim.opacity > 0
    TabTrap { active: box.shown }

    // Modal: while it is up no window shortcut (B, Ctrl+O, F11…) acts behind it.
    Keys.onShortcutOverride: event => event.accepted = box.shown
    // Esc cancels; Tab moves between cancel and the action, where Space/Enter press
    // the focused button. The box itself takes focus first, so a stray Enter
    // does not confirm a delete, reset or restart.
    Keys.onPressed: event => {
        if (!box.shown) return
        event.accepted = true
        if (event.key === Qt.Key_Escape) box.reject()
        // Only reached while the box itself has focus: a focused button moves
        // Tab itself, and TabTrap keeps that inside.
        else if (event.key === Qt.Key_Tab) rejectButton.forceActiveFocus()
        else if (event.key === Qt.Key_Backtab) (acceptButton.enabled ? acceptButton : rejectButton).forceActiveFocus()
    }

    Rectangle {
        id: scrim
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.55)
        opacity: box.shown ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.d(200) } }
        // Consumes the click so it does not also reach what is underneath.
        MouseArea { anchors.fill: parent; enabled: box.shown; acceptedButtons: Qt.AllButtons; onClicked: box.reject() }
    }

    Rectangle {
        id: card
        // Cut out of the native video window (main.cpp syncVideoCovers).
        objectName: "videoCover"
        property real coverRadius: 16
        anchors.centerIn: parent
        width: Math.min(box.cardWidth, box.width - 32)
        height: col.implicitHeight + 32
        radius: 16
        color: Theme.dialog
        border.width: 1
        border.color: Theme.stroke2
        opacity: box.shown ? 1 : 0
        // As for the box: Tab skips hidden buttons, so not one frame into the fade.
        visible: box.shown || opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.d(200) } }
        property real motionS: box.shown ? 1 : 0.9
        property real motionDy: box.shown ? 0 : 14
        Behavior on motionS { NumberAnimation { duration: Theme.d(550); easing.bezierCurve: Theme.spring } }
        Behavior on motionDy { NumberAnimation { duration: Theme.d(550); easing.bezierCurve: Theme.spring } }
        transform: [
            Scale { origin.x: card.width / 2; origin.y: card.height / 2; xScale: card.motionS; yScale: card.motionS },
            Translate { y: card.motionDy }
        ]
        // Swallow clicks so they do not reach the scrim.
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

        ColumnLayout {
            id: col
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 16
            spacing: 14
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Rectangle {
                    implicitWidth: 34; implicitHeight: 34; radius: 10
                    color: Theme.tint(0.06)
                    VIcon { anchors.centerIn: parent; name: box.glyph }
                }
                Text {
                    Layout.fillWidth: true
                    text: box.title
                    color: Theme.t1
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsH2
                    font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                    wrapMode: Text.WordWrap
                }
            }
            Text {
                Layout.fillWidth: true
                visible: box.text.length > 0
                text: box.text
                color: Theme.t2
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
                wrapMode: Text.WordWrap
                lineHeight: 1.3
            }
            ColumnLayout {
                id: extraCol
                Layout.fillWidth: true
                spacing: 10
                visible: children.length > 0
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }
                VButton {
                    id: rejectButton
                    objectName: box.objectName + "-reject"
                    text: box.rejectText
                    onClicked: box.reject()
                }
                VButton {
                    id: acceptButton
                    objectName: box.objectName + "-accept"
                    text: box.acceptText
                    enabled: box.acceptEnabled
                    iconName: box.acceptIcon
                    primary: true
                    onClicked: box.accept()
                }
            }
        }
    }
}
