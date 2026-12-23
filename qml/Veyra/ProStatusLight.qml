// Professional-view reusable presentation component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Effects

RowLayout {
    id: light
    spacing: 8
    // 0 = standalone / unconstrained action wrap (keeps StatusLight Quick test contract);
    // ProStatusSummary passes 1 or 2 inside fixed-height status bars so the viewport never bounces.
    property int maximumLines: 0
    readonly property string action: veyra.runStatusAction
    readonly property string summary: veyra.runStatus + (action.length > 0 ? " · " + action : "")
    readonly property string description: summary + (veyra.runStatusDetail.length > 0 ? " · " + veyra.runStatusDetail : "")
    readonly property color tone: veyra.runStatusLevel === "ok" ? Theme.ok
                                : veyra.runStatusLevel === "warn" ? Theme.warn
                                : veyra.runStatusLevel === "err" ? Theme.err : Theme.tint(0.3)
    Item {
        Layout.fillWidth: true
        Layout.minimumWidth: 32
        Layout.preferredHeight: 4
        Rectangle {
            id: strip
            anchors.fill: parent
            radius: 2
            color: light.tone
            opacity: veyra.runStatusLevel === "idle" ? 0.35 : 0.9
            Behavior on color { enabled: strip.visible; ColorAnimation { duration: Theme.d(300) } }
        }
        // Skip MultiEffect glow in software UI mode to save CPU overhead.
        Loader {
            anchors.fill: strip
            active: veyra.runStatusLevel !== "idle" && !(typeof vySoftwareUi !== "undefined" && vySoftwareUi)
            sourceComponent: MultiEffect {
                source: strip
                opacity: strip.opacity
                shadowEnabled: true; shadowColor: light.tone; shadowBlur: 0.6; shadowVerticalOffset: 0; blurMax: 12; autoPaddingEnabled: true
            }
        }
    }
    ColumnLayout {
        spacing: 2
        Layout.maximumWidth: Math.max(0, light.width - 40)
        Layout.preferredWidth: Math.min(implicitWidth, light.width * 0.85)
        Text {
            objectName: "run-status"
            Layout.fillWidth: true
            text: (light.action.length > 0 ? light.summary : light.description).replace(/ fps\b/g, "\u00A0fps")
            color: light.tone
            font.family: Theme.fontUi
            font.pixelSize: 11
            font.weight: Font.Medium
            horizontalAlignment: Text.AlignRight
            wrapMode: light.maximumLines === 1 ? Text.NoWrap : Text.Wrap
            maximumLineCount: light.maximumLines > 0 ? light.maximumLines : (light.action.length > 0 ? 2147483647 : 2)
            elide: (light.maximumLines > 0 || light.action.length === 0) ? Text.ElideRight : Text.ElideNone
            Accessible.name: text
            Accessible.description: veyra.runStatusHint
        }
        HoverHandler { id: statusHover }
        ToolTip {
            id: statusTip
            objectName: "run-status-tooltip"
            visible: statusHover.hovered && text.length > 0
            delay: 400
            width: Math.min(360, Math.max(0, light.Window.width - 24))
            text: light.description + (veyra.runStatusHint.length > 0 ? "\n\n" + veyra.runStatusHint : "")
            background: Rectangle {
                color: Theme.dialog
                border.color: Theme.stroke2
                border.width: 1
                radius: 6
            }
            contentItem: Text {
                text: statusTip.text
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
        }
    }
}
