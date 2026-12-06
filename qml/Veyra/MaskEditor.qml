import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: editor
    property var bridge: veyra
    property bool hud: false
    property string namePrefix: "protection"
    readonly property var maskState: hud ? bridge.exclusionState : bridge.protectionState
    readonly property var regions: maskState.regions || []
    readonly property string drawShape: maskState.drawShape || ""
    Layout.fillWidth: true
    spacing: 8
    Text {
        Layout.fillWidth: true
        text: editor.drawShape.length>0
              ? qsTr("Drag a region on the picture. Press Esc to cancel.")
              : editor.hud
                ? qsTr("Outline the crosshair or HUD in up to 4 regions. Background frame generation and video enhancements stay active.")
                : qsTr("Exclude NR processing inside the regions. Up to 4 regions.")
        wrapMode: Text.WordWrap
        color: editor.drawShape.length>0?Theme.accent:Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: 11
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        VButton {
            objectName: editor.namePrefix+"-draw-rect"
            text: qsTr("Draw rectangle")
            primary: editor.drawShape==="rect"
            onClicked: editor.bridge.beginMaskDraw(editor.hud,editor.drawShape==="rect"?"":"rect")
        }
        VButton {
            objectName: editor.namePrefix+"-draw-ellipse"
            text: qsTr("Draw circle")
            primary: editor.drawShape==="ellipse"
            onClicked: editor.bridge.beginMaskDraw(editor.hud,editor.drawShape==="ellipse"?"":"ellipse")
        }
        Item { Layout.fillWidth: true }
        VButton {
            text: qsTr("Clear")
            ghost: true
            visible: editor.regions.length>0
            onClicked: editor.bridge.clearMaskRegions(editor.hud)
        }
    }
    VRow {
        visible: editor.hud
        label: qsTr("Show region outlines")
        hint: qsTr("Select a region to move it. Outlines are excluded from recordings and exports.")
        VSwitch {
            objectName: editor.namePrefix+"-show-regions"
            checked: editor.bridge.exclusionOverlayVisible
            onToggled: checked => editor.bridge.exclusionOverlayVisible = checked
        }
    }
    Repeater {
        model: editor.regions
        delegate: ColumnLayout {
            id: regionRow
            required property var modelData
            required property int index
            Layout.fillWidth: true
            spacing: 4
            VRow {
                label: (regionRow.modelData.ellipse?qsTr("Circle "):qsTr("Rectangle "))+(regionRow.index+1)
                value: Math.round(regionRow.modelData.left*100)+","+Math.round(regionRow.modelData.top*100)+" → "
                       +Math.round(regionRow.modelData.right*100)+","+Math.round(regionRow.modelData.bottom*100)+" %"
                Row {
                    spacing: 6
                    VButton {
                        visible: editor.hud
                        objectName: editor.namePrefix+"-select-"+regionRow.index
                        text: editor.maskState.selected === regionRow.modelData.index ? qsTr("Selected") : qsTr("Select")
                        primary: editor.maskState.selected === regionRow.modelData.index
                        onClicked: editor.bridge.selectExclusionRegion(regionRow.modelData.index)
                    }
                    VButton {
                        objectName: editor.namePrefix+"-remove-"+regionRow.index
                        icon: true; ghost: true; iconName: "x"
                        onClicked: editor.bridge.removeMaskRegion(editor.hud,regionRow.modelData.index)
                    }
                }
            }
        }
    }
    VRow {
        label: qsTr("Feather (pixels)")
        value: Number(editor.maskState.feather || 0).toFixed(0)+" px"
        VSlider {
            objectName: editor.namePrefix+"-feather"
            implicitWidth: 110
            valueFromModel: true
            from: 0; to: 64
            value: editor.maskState.feather || 0
            onMoved: value=>editor.bridge.setMaskFeather(editor.hud,Math.round(value))
        }
    }
}
