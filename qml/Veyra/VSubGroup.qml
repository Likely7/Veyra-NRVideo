// .sub — the nested collapsible panel inside an accordion body.
//
// From pages.css .editor .sub: a slim rounded strip whose summary row shows the
// group name, an item count on the right, and a chevron that flips when open.
// The design uses one for each advanced group (模型参数 6 项, 增强变化量 5 项,
// 实验 2 项).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Keyboard.js" as K

Rectangle {
    id: sub
    property string label: ""
    property int count: 0
    property bool expanded: false
    property bool instantExpansion: false
    default property alias content: inner.data

    implicitHeight: header.implicitHeight + (expanded ? inner.implicitHeight + 8 : 0)
    radius: 9
    color: Theme.tint(0.03)
    clip: true
    Behavior on implicitHeight {
        enabled: !sub.instantExpansion
        NumberAnimation { duration: Theme.d(450); easing.bezierCurve: Theme.springSoft }
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: 0

        Item {
            id: header
            Layout.fillWidth: true
            implicitHeight: Math.max(30, groupLabel.implicitHeight + 10)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    id: groupLabel
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: sub.label
                    color: Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: 12
                }
                Text {
                    visible: sub.count > 0
                    text: sub.count + qsTr(" 项")
                    color: Theme.t3
                    font.family: Theme.fontUi
                    font.pixelSize: 11
                }
                VIcon {
                    name: "down"
                    color: Theme.t3
                    rotation: sub.expanded ? 180 : 0
                    Behavior on rotation { NumberAnimation { duration: Theme.d(300); easing.bezierCurve: Theme.spring } }
                }
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            function toggle() { sub.expanded = !sub.expanded }
            TapHandler { gesturePolicy: TapHandler.WithinBounds; longPressThreshold: 0; onTapped: header.toggle() }
            // Keyboard and screen readers, as VAccordion's header.
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: sub.label
            Accessible.description: sub.expanded ? qsTr("已展开") : qsTr("已收起")
            Accessible.onPressAction: header.toggle()
            Keys.onShortcutOverride: event => event.accepted = K.isActivateKey(event)
            Keys.onPressed: event => K.activate(event, () => header.toggle())
            VFocusRing { anchors.margins: 1; radius: 8 }
        }

        ColumnLayout {
            id: inner
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            Layout.bottomMargin: 8
            spacing: 2
            visible: sub.expanded || sub.height > header.implicitHeight + 1
            opacity: sub.expanded ? 1 : 0
            Behavior on opacity {
                enabled: !sub.instantExpansion
                NumberAnimation { duration: Theme.d(180); easing.type: Easing.OutCubic }
            }
        }
    }
}
