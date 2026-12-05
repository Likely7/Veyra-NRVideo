import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Keyboard.js" as K
Rectangle {
    id: sel
    property string value: ""
    property string displayValue: value
    readonly property bool compactLabel: displayValue !== value
    readonly property var selectedOption: options.find(o => o.label === value) || ({})
    readonly property color valueColor: selectedOption.danger === true ? Theme.err
                                       : selectedOption.gold === true ? Theme.warn : Theme.t1
    property var options: []      // [{ id, label, danger?, gold? }]
    // .pop h6: the design titles a select's menu with the row label (core.js sel()).
    property string title: ""
    signal picked(string id)

    implicitWidth: 150
    implicitHeight: compactLabel ? 30 : Math.max(30, valueLabel.implicitHeight + 8)
    radius: 9
    // A disabled select reads as such (callers may still set their own opacity).
    opacity: enabled ? 1 : 0.4
    color: hover.hovered ? Theme.tint(0.09) : Theme.tint(0.05)
    border.width: 1
    border.color: Theme.stroke
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    function openMenu() { menu.openAt(sel, "down") }
    TapHandler { gesturePolicy: TapHandler.WithinBounds; longPressThreshold: 0; onTapped: sel.openMenu() }

    // Keyboard and screen readers: Tab reaches it, Space/Enter/Down open the
    // menu (arrows and Enter pick there), Narrator reads row label and value.
    activeFocusOnTab: enabled
    Accessible.role: Accessible.ComboBox
    Accessible.name: menu.title
    Accessible.description: sel.value
    Accessible.onPressAction: sel.openMenu()
    Keys.onShortcutOverride: event => event.accepted = K.isActivateKey(event) || event.key === Qt.Key_Down
    Keys.onPressed: event => {
        if (K.activate(event, () => sel.openMenu())) return
        if (event.key === Qt.Key_Down) { event.accepted = true; sel.openMenu() }
    }
    VFocusRing {}

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 10
        Text {
            id: valueLabel
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: sel.displayValue
            color: sel.valueColor
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
            font.weight: Font.Medium
            wrapMode: sel.compactLabel ? Text.NoWrap : Text.Wrap
            elide: sel.compactLabel ? Text.ElideRight : Text.ElideNone
        }
        VIcon { name: "down"; size: 14; color: Theme.t3 }
    }

    ToolTip.visible: hover.hovered && (sel.compactLabel || valueLabel.truncated)
    ToolTip.delay: 500
    ToolTip.text: sel.value

    VMenu {
        id: menu
        // Default to the enclosing VRow's label, as the design's sel(label, ...) does.
        title: sel.title.length > 0 ? sel.title : K.rowLabel(sel)
        items: sel.options.map(o => ({ label: o.label, checked: o.label === sel.value, disabled: o.disabled === true, danger: o.danger === true, gold: o.gold === true, note: o.note || "" }))
        onPicked: (i, o) => sel.picked(sel.options[i].id)
    }
}
