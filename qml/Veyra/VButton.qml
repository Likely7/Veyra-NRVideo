import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Keyboard.js" as K
Rectangle {
    id: btn
    property string text: ""
    property bool primary: false
    property bool ghost: false
    property bool danger: false
    property bool icon: false
    property string glyph: ""
    // A Lucide name from IconData.js; drawn before the text with the design's 7px gap.
    property string iconName: ""
    // A chevron (or any icon) after the text: the design's dropdown buttons.
    property string trailingIcon: ""
    // Hover tooltip, for icon-only buttons.
    property string tip: ""
    // Long labels (a file name in the source button) elide in the middle.
    property int maxTextWidth: 0
    // Font size override: Default 0 means using Theme.fsBody (normal size for all buttons).
    // Short buttons in narrow containers (such as the account area in the 100px sidebar) need a smaller font size to fit.
    // However, changing the font size of the entire VButton to a smaller size will affect the entire application, so it is covered by instances.
    // Font-size override: 0 means Theme.fsBody, the normal button size. Narrow
    // containers (the 100px rail's account block) need a smaller size for a short
    // label, and changing VButton globally would resize every button, so this is per
    // instance.
    property int fontSize: 0
    signal clicked()

    implicitWidth: icon ? Theme.ctlHeight : (Math.min(label.implicitWidth, maxTextWidth > 0 ? maxTextWidth : label.implicitWidth)
        + (iconName.length ? 25 : 0) + (trailingIcon.length ? 19 : 0) + 24)
    implicitHeight: Theme.ctlHeight
    radius: Theme.rCtl
    color: primary ? (enabled ? Theme.accent : Theme.card3)
         : danger && hover.hovered ? Qt.rgba(Theme.err.r, Theme.err.g, Theme.err.b, 0.14)
         : ghost ? (hover.hovered ? Theme.tint(0.07) : "transparent")
         : (hover.hovered ? Theme.card3 : Theme.card2)
    border.width: ((primary && enabled) || ghost) ? 0 : 1
    border.color: (primary && !enabled) ? Theme.stroke
                : danger && hover.hovered ? Qt.rgba(Theme.err.r, Theme.err.g, Theme.err.b, 0.45)
                : (hover.hovered ? Theme.tint(0.22) : Theme.stroke2)
    Behavior on color { ColorAnimation { duration: Theme.d(Theme.durFast) } }
    // .btn:active { transform: scale(.95) }
    // A disabled button reads as such while keeping disabled primary labels legible.
    opacity: enabled ? 1.0 : (primary ? 0.78 : 0.45)
    scale: tap.pressed ? 0.95 : 1.0
    Behavior on scale { NumberAnimation { duration: Theme.d(400); easing.bezierCurve: Theme.spring } }

    // The dusk palette's sunset accent: a primary button is the gradient.
    VAccentFill {
        anchors.fill: parent
        radius: parent.radius
        visible: btn.primary && btn.enabled && Theme.accentGradient
    }

    Row {
        id: content
        anchors.centerIn: parent
        spacing: 7
        VIcon {
            visible: btn.iconName.length > 0
            anchors.verticalCenter: parent.verticalCenter
            name: btn.iconName
            color: label.color
        }
        Text {
            id: label
            visible: text.length > 0
            width: Math.max(0, Math.min(implicitWidth, btn.maxTextWidth > 0 ? btn.maxTextWidth : implicitWidth,
                btn.width - 24 - (btn.iconName.length ? 25 : 0) - (btn.trailingIcon.length ? 19 : 0)))
            elide: Text.ElideMiddle
            anchors.verticalCenter: parent.verticalCenter
            text: btn.glyph.length > 0 ? btn.glyph + (btn.text.length > 0 ? "  " + btn.text : "") : btn.text
            color: btn.primary ? (btn.enabled ? Theme.accentInk : Theme.t3)
                 : (btn.danger && hover.hovered ? Theme.err : (btn.ghost ? Theme.t2 : Theme.t1))
            font.family: Theme.fontUi
            font.pixelSize: btn.fontSize > 0 ? btn.fontSize : Theme.fsBody
            font.weight: btn.primary ? Font.DemiBold : Font.Medium
            font.variableAxes: btn.primary ? Theme.axesDemiBold : ({})
        }
        VIcon {
            visible: btn.trailingIcon.length > 0
            anchors.verticalCenter: parent.verticalCenter
            name: btn.trailingIcon
            size: 12
            color: Theme.t3
        }
    }
    ToolTip.visible: (tip.length > 0 || label.truncated) && hover.hovered
    ToolTip.delay: 500
    ToolTip.text: tip.length > 0 ? tip : label.text
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    // A tap takes no focus, so a text field being edited never saw editingFinished
    // and its onEdited value was lost when the button acted (PS5 address, screen
    // crop). Finish that edit first, as a focus change would.
    function finishTextEdit() {
        const field = btn.Window.activeFocusItem
        if (field !== btn && K.isTextInput(field)) field.focus = false
    }
    function activate() { btn.finishTextEdit(); btn.clicked() }
    // longPressThreshold 0: a click held before release still counts (it was
    // dropped after the platform long-press time, ~0.8 s).
    TapHandler { id: tap; gesturePolicy: TapHandler.WithinBounds; longPressThreshold: 0; onTapped: btn.activate() }

    // Keyboard and screen readers: Tab reaches the button, Space/Enter press it,
    // and Narrator reads its label (or its tooltip for icon-only buttons).
    // Accepting Space/Enter as ShortcutOverride keeps the window's shortcuts
    // (Space = play/pause) off them while the button has focus.
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Button
    Accessible.name: text.length > 0 ? text : tip
    Accessible.description: text.length > 0 ? tip : ""
    Accessible.onPressAction: btn.activate()
    Keys.onShortcutOverride: event => event.accepted = K.isActivateKey(event)
    Keys.onPressed: event => K.activate(event, () => btn.activate())
    VFocusRing {}
}
