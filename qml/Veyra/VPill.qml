import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Keyboard.js" as K
Rectangle {
    id: pill
    property string key: ""
    property string value: ""
    property real maximumValueWidth: Number.POSITIVE_INFINITY
    // Child items (e.g. a status dot) sit in the row before the text, not at
    // the pill's top-left corner.
    default property alias leading: lead.data
    signal clicked()
    implicitWidth: pillRow.implicitWidth + 21
    implicitHeight: Theme.ctlHeight
    radius: 999
    color: hover.hovered ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(1, 1, 1, 0.05)
    border.width: 1
    border.color: Theme.stroke2
    scale: tap.pressed ? 0.95 : 1.0
    Behavior on scale { NumberAnimation { duration: Theme.d(400); easing.bezierCurve: Theme.spring } }
    RowLayout {
        id: pillRow
        anchors.centerIn: parent
        spacing: 7
        Row { id: lead; visible: children.length > 0; Layout.alignment: Qt.AlignVCenter }
        Text { visible: pill.key.length > 0; text: pill.key; color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody }
        Text {
            id: valueLabel
            Layout.maximumWidth: pill.maximumValueWidth
            text: pill.value
            elide: Text.ElideRight
            color: Theme.t1
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
            font.weight: Font.Medium
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    ToolTip.visible: hover.hovered && valueLabel.truncated
    ToolTip.text: pill.value
    TapHandler { id: tap; gesturePolicy: TapHandler.WithinBounds; longPressThreshold: 0; onTapped: pill.clicked() }
    // Keyboard and screen readers, as VButton.
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Button
    Accessible.name: key.length > 0 ? key + " " + value : value
    Accessible.onPressAction: pill.clicked()
    Keys.onShortcutOverride: event => event.accepted = K.isActivateKey(event)
    Keys.onPressed: event => K.activate(event, () => pill.clicked())
    VFocusRing {}
}
