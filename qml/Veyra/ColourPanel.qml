import QtQuick
import QtQuick.Layouts
import QtQuick.Window

// Shared by list and node inspectors: the bridge selects the actual Color node.
ColumnLayout {
    id: panel
    required property var api
    readonly property var state:api.colourState
    property bool originalHeld: false
    onOriginalHeldChanged: api.holdOriginal(originalHeld)
    onVisibleChanged: { if (!visible) originalHeld = false }
    Component.onDestruction: { if (originalHeld) api.holdOriginal(false) }
    Connections {
        target: panel.Window.window
        function onActiveChanged() {
            if (panel.Window.window && !panel.Window.window.active) panel.originalHeld = false
        }
    }
    property string curveMode:"points"
    // Node cards (N2): only the groups, all folded, each with its item count;
    // the card header carries the switch.
    property bool compact:false
    // The tab redraw staggers this column's cards (ProPage M31).
    readonly property Item sectionColumn:panel
    readonly property var sectionCounts:[6,4,1,1,3,7,3,3]
    readonly property var sections:[qsTr("Light"),qsTr("Color"),qsTr("Curves"),qsTr("Mixer"),qsTr("Color grading"),qsTr("Calibrate"),"LUT",qsTr("Effects")]
    readonly property var light:["exposure","contrast","highlights","shadows","whites","blacks"]
    readonly property var colour:["temperature","tint","vibrance","saturation"]
    readonly property var parametric:["paramHighlights","paramLights","paramDarks","paramShadows","splitHighlights","splitMidtones","splitShadows"]
    spacing:6
    Gradient {id:temperatureTrack;orientation:Gradient.Horizontal
        GradientStop {position:0;color:"#4F8BFF"}
        GradientStop {position:0.5;color:"#DDDDDD"}
        GradientStop {position:1;color:"#FFB547"}}
    Gradient {id:tintTrack;orientation:Gradient.Horizontal
        GradientStop {position:0;color:"#4CD964"}
        GradientStop {position:0.5;color:"#DDDDDD"}
        GradientStop {position:1;color:"#FF5AC8"}}
    Gradient {id:vibranceTrack;orientation:Gradient.Horizontal
        GradientStop {position:0;color:"#777777"}
        GradientStop {position:1;color:"#FF9A3D"}}
    Gradient {id:saturationTrack;orientation:Gradient.Horizontal
        GradientStop {position:0;color:"#777777"}
        GradientStop {position:1;color:"#FF5A5A"}}
    Gradient {id:greenCalibrationTrack;orientation:Gradient.Horizontal
        GradientStop {position:0;color:"#777777"}
        GradientStop {position:1;color:"#4CD964"}}
    Gradient {id:blueCalibrationTrack;orientation:Gradient.Horizontal
        GradientStop {position:0;color:"#777777"}
        GradientStop {position:1;color:"#4F8BFF"}}
    function valueFor(key){
        let value=state
        for(const part of key.split("."))value=value[part]
        return Number(value)
    }
    function descriptor(key){
        const found=api.colourParameters.find(p=>p.name===key)
        if(found)return found
        const parts=key.split(".")
        return {name:key,label:[qsTr("Red primary"),qsTr("Green primary"),qsTr("Blue primary")][Number(parts[1])]+
            (parts[0]==="calibrationHue"?qsTr(" · hue"):qsTr(" · saturation")),min:-100,max:100,step:1,defaultValue:0}
    }
    component NameField: Rectangle {
        property alias text: field.text
        property string placeholder: ""
        signal accepted()
        implicitHeight: Math.max(30, placeholderLabel.implicitHeight + 8)
        radius: 9
        color: Theme.tint(0.04)
        border.width: 1
        border.color: field.activeFocus ? Theme.accent : Theme.stroke
        TextInput {
            id: field
            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody
            selectByMouse: true; clip: true; maximumLength: 48
            onAccepted: parent.accepted()
        }
        Text {
            id: placeholderLabel
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left; anchors.leftMargin: 10
            anchors.right: parent.right; anchors.rightMargin: 10
            wrapMode: Text.Wrap
            visible: field.text.length === 0
            text: parent.placeholder; color: Theme.t3
            font.family: Theme.fontUi; font.pixelSize: Theme.fsBody
        }
    }
    component ParameterRows: ColumnLayout {
        id: rows
        property var keys:[]
        spacing:0
        Repeater {
            model:rows.keys.length
            delegate:Item {
                required property int index
                readonly property string key:rows.keys[index]
                readonly property var spec:panel.descriptor(key)
                Layout.fillWidth:true
                implicitHeight: Math.max(Theme.rowMinHeight, parameterLabel.implicitHeight + 6)
                Text {
                    id: parameterLabel
                    anchors.left: parent.left
                    anchors.right: paramSlider.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text:spec.label;color:Theme.t2
                    font.family:Theme.fontUi;font.pixelSize:Theme.fsBody
                    wrapMode:Text.Wrap
                }
                VSlider {
                    id:paramSlider
                    objectName:"colour-param-"+key
                    valueFromModel:true
                    resettable:true;defaultValue:spec.defaultValue
                    anchors.right: parameterValue.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(150, parent.width * 0.5)
                    from:spec.min;to:spec.max;center:from<0&&to>0
                    showCenterFill:true
                    Accessible.name:spec.label
                    value:panel.valueFor(key)
                    trackGradient:key==="temperature"?temperatureTrack:key==="tint"?tintTrack:
                        key==="vibrance"?vibranceTrack:key==="saturation"||key==="calibrationHue.0"?saturationTrack:
                        key==="calibrationHue.1"?greenCalibrationTrack:key==="calibrationHue.2"?blueCalibrationTrack:null
                    onMoved:value=>panel.api.setColourParameter(key,Math.round(value/spec.step)*spec.step)
                }
                VSliderValue {
                    id: parameterValue
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(40, implicitWidth)
                    slider:paramSlider
                    text:panel.valueFor(key).toFixed(spec.step<1?2:0)
                }
            }
        }
    }
    // color.js.ctop: the color switch with its note, then the tool row -
    // undo / redo / copy / paste on the left, press and hold to see the original image and restore with one click on the right.
    Rectangle {
        id: colourTop
        objectName:"colour-top"
        visible:!panel.compact
        Layout.fillWidth:true
        implicitHeight:topCol.implicitHeight+10
        radius:12
        color:Theme.card2
        border.width:1
        border.color:Theme.stroke
        property real motionDy:0
        transform:Translate {y:colourTop.motionDy}
        // The tool row at its full labels. A layout whose children need more than
        // its width grows past its anchors, which pushed the color switch out of the
        // card once the inspector scrollbar took its gutter (field report 2026-10-05,
        // 125-150 % scale); narrower than this, one-click restore keeps only its icon.
        TextMetrics {id:holdMetrics;font.family:Theme.fontUi;font.pixelSize:Theme.fsBody;font.weight:Font.Medium;text:qsTr("Hold for original")}
        TextMetrics {id:resetMetrics;font.family:Theme.fontUi;font.pixelSize:Theme.fsBody;font.weight:Font.Medium;text:qsTr("Reset all")}
        readonly property bool compactTools:topCol.width<4*28+5*2+holdMetrics.advanceWidth+resetMetrics.advanceWidth+2*47+8
        ColumnLayout {
            id:topCol
            anchors.left:parent.left;anchors.right:parent.right;anchors.top:parent.top
            anchors.leftMargin:12;anchors.rightMargin:12;anchors.topMargin:2
            spacing:2
            RowLayout {
                Layout.fillWidth:true
                Layout.minimumHeight:44
                spacing:10
                ColumnLayout {
                    Layout.fillWidth:true
                    spacing:2
                    Text {
                        text:panel.state.index<0?qsTr("No color node"):veyra.nodeMode===1?qsTr("Color · instance ")+(panel.state.index+1):qsTr("Color")
                        color:Theme.t1;font.family:Theme.fontUi;font.pixelSize:13
                        font.weight:Font.DemiBold;font.variableAxes:Theme.axesDemiBold
                    }
                    Text {
                        Layout.fillWidth:true
                        text:panel.state.enabled?qsTr("When off, this path does not exist at all: zero cost"):qsTr("Off · settings kept but not applied")
                        color:Theme.t3;font.family:Theme.fontUi;font.pixelSize:11
                        wrapMode:Text.Wrap
                    }
                }
                VSwitch {objectName:"colour-master";checked:panel.state.enabled;onToggled:checked=>panel.api.colorEnabled=checked}
            }
            RowLayout {
                objectName:"colour-tools"
                Layout.fillWidth:true
                Layout.bottomMargin:6
                spacing:2
                VButton {
                    objectName:"colour-undo"
                    icon:true;ghost:true;iconName:"undo";implicitWidth:28;implicitHeight:28
                    tip:qsTr("Undo");enabled:panel.api.colourCanUndo
                    onClicked:panel.api.colourUndo()
                }
                VButton {
                    objectName:"colour-redo"
                    icon:true;ghost:true;iconName:"refresh";implicitWidth:28;implicitHeight:28
                    tip:qsTr("Redo");enabled:panel.api.colourCanRedo
                    onClicked:panel.api.colourRedo()
                }
                VButton {
                    objectName:"colour-copy"
                    icon:true;ghost:true;iconName:"copy";implicitWidth:28;implicitHeight:28
                    tip:qsTr("Copy color settings");enabled:panel.state.index>=0
                    onClicked:panel.api.colourCopy()
                }
                VButton {
                    objectName:"colour-paste"
                    icon:true;ghost:true;iconName:"import";implicitWidth:28;implicitHeight:28
                    tip:qsTr("Paste color settings");enabled:panel.api.colourCanPaste&&panel.state.index>=0
                    onClicked:panel.api.colourPaste()
                }
                Item {Layout.fillWidth:true}
                VButton {
                    objectName:"colour-original-hold"
                    implicitHeight:28
                    iconName:"eye"
                    text:panel.originalHeld?qsTr("Release to go back"):qsTr("Hold for original")
                    Accessible.name:qsTr("Hold to see the original; release to go back to the enhanced picture")
                    MouseArea {
                        anchors.fill:parent
                        acceptedButtons:Qt.LeftButton
                        onPressed:panel.originalHeld=true
                        onReleased:panel.originalHeld=false
                        onCanceled:panel.originalHeld=false
                    }
                }
                VButton {
                    objectName:"colour-reset-all"
                    implicitHeight:28
                    ghost:true;iconName:"reset"
                    icon:colourTop.compactTools
                    text:icon?"":qsTr("Reset all")
                    tip:icon?qsTr("Reset all"):""
                    Accessible.name:qsTr("Reset all")
                    onClicked:panel.api.resetColourGroup(-1)
                }
            }
        }
    }
    VRow {
        visible: !panel.compact
        label: qsTr("Color grading position")
        VSeg {
            objectName: "colour-nr-placement"
            options: [{id:"pre",label:qsTr("Before NR")},{id:"post",label:qsTr("After NR")}]
            current: panel.state.afterNr ? "post" : "pre"
            onPicked: id => panel.api.setColourAfterNr(id === "post")
        }
    }
    // Colour presets: one Color node's settings (ColorLookStore), not the
    // whole-chain presets. Applying one replaces this instance only.
    VRow {
        visible:!panel.compact
        label:qsTr("Color presets")
        VSelect {
            objectName:"colour-look-select"
            implicitWidth:170
            value:panel.api.colourLooks.length?qsTr("Apply preset…"):qsTr("No color presets yet")
            options:panel.api.colourLooks.map(l=>({id:String(l.index),label:l.name+(l.lut?" · LUT":"")}))
            onPicked:id=>panel.api.applyColourLook(Number(id))
        }
    }
    RowLayout {
        visible:!panel.compact
        Layout.fillWidth:true
        spacing:6
        NameField {
            id:lookName
            objectName:"colour-look-name"
            Layout.fillWidth:true
            placeholder:qsTr("New preset name")
            onAccepted:saveLook.clicked()
        }
        VButton {
            id:saveLook
            objectName:"colour-look-save"
            text:qsTr("Save")
            enabled:lookName.text.trim().length>0&&panel.state.index>=0
            onClicked:{
                const name=lookName.text.trim()
                const exists=panel.api.colourLooks.some(l=>l.name===name)
                const save=()=>{ if(panel.api.saveColourLook(name,exists))lookName.text="" }
                // Saving under an existing name replaces that preset: ask first.
                if(exists)lookConfirm.ask(qsTr("Replace colour preset “%1”?").arg(name),qsTr("The existing preset with this name is replaced. This cannot be undone."),qsTr("Replace"),save)
                else save()
            }
        }
        VButton {
            id:lookMore
            objectName:"colour-look-more"
            text:qsTr("Manage");ghost:true
            Accessible.name:qsTr("Color presets · import/export/delete")
            onClicked:lookMenu.openAt(lookMore,"down")
        }
        VMenu {
            id:lookMenu
            title:qsTr("Color presets")
            items:[{act:"import",label:qsTr("Import .vpcolor…"),icon:"import"}]
                .concat(panel.api.colourLooks.map(l=>({act:"export",look:l.index,label:qsTr("Export \"")+l.name+"\"...",icon:"upload"})))
                .concat(panel.api.colourLooks.map(l=>({act:"delete",look:l.index,label:qsTr("Delete \"")+l.name+"\"",icon:"trash"})))
            onPicked:(i,item)=>{
                if(item.act==="import")panel.api.importColourLookDialog()
                else if(item.act==="export")panel.api.exportColourLookDialog(item.look)
                else if(item.act==="delete"){
                    const look=panel.api.colourLooks.find(l=>l.index===item.look)
                    lookConfirm.askRemove(qsTr("colour preset “%1”").arg(look?look.name:""),
                        qsTr("The preset file is deleted. This cannot be undone."),()=>panel.api.deleteColourLook(item.look))
                }
            }
        }
        // Over the whole window: this panel also sits inside small node cards.
        // The hidden holder keeps the box out of this layout until it is reparented.
        Item {
            visible:false
            VConfirm {
                id:lookConfirm
                objectName:"colour-look-confirm"
                parent:panel.Window.window?panel.Window.window.contentItem:null
                glyph:"trash"
            }
        }
    }
    Repeater {
        model:8
        delegate:VAccordion {
            id: section
            required property int index
            objectName:"colour-section-"+index
            Layout.fillWidth:true
            title:panel.sections[index];glyph:"palette";hue:"#E0C341"
            summary:panel.compact?panel.sectionCounts[index]+qsTr(" items"):""
            open:!panel.compact&&index<2
            enabledSwitch:false
            compactHeader:true
            bypassed:index<7&&(panel.state.groupBypassMask&(1<<index))!==0
            headerLeadingActions: [
                VButton {
                    objectName:"colour-bypass-"+section.index
                    visible:section.index<7
                    icon:true;iconName:section.bypassed?"eyeoff":"eye"
                    ghost:true;implicitWidth:24;implicitHeight:24;radius:7
                    Accessible.name:panel.sections[section.index]+(section.bypassed?qsTr(" · restore"):qsTr(" · bypass"))
                    onClicked:panel.api.setColourOption("groupBypassMask",panel.state.groupBypassMask^(1<<section.index))
                }
            ]
            headerActions: [
                VButton {
                    objectName:"colour-reset-"+section.index
                    icon:true;iconName:"reset";ghost:true;implicitWidth:26;implicitHeight:26
                    Accessible.name:panel.sections[section.index]+qsTr(" · reset")
                    onClicked:panel.api.resetColourGroup(section.index)
                }
            ]
            ParameterRows {
                Layout.fillWidth:true
                visible:section.index===0||section.index===1||section.index===7
                keys:section.index===0?panel.light:section.index===1?panel.colour:
                    section.index===7?["texture","clarity","dehaze"]:[]
            }
            Text {
                Layout.fillWidth:true;visible:section.index===1
                text:qsTr("Temperature is relative; a capture card has no shooting white balance.")
                color:Theme.t3;font.pixelSize:11;wrapMode:Text.WordWrap
            }
            Loader {
                Layout.fillWidth:true;active:section.index===2&&panel.visible&&section.open;visible:active
                sourceComponent:ColumnLayout {
                VSeg {
                    objectName:"colour-curve-mode"
                    options:[{id:"points",label:qsTr("Point curve")},{id:"parametric",label:qsTr("Parametric curve")}]
                    current:panel.curveMode;onPicked:id=>panel.curveMode=id
                }
                ColourCurve {
                    objectName:"colour-curve"
                    Layout.fillWidth:true;visible:panel.curveMode==="points"
                    curves:panel.state.curves;samples:panel.state.curveSamples
                    onEdited:(channel,points)=>panel.api.setColourCurve(channel,points)
                }
                ParameterRows {Layout.fillWidth:true;visible:panel.curveMode==="parametric";keys:panel.parametric}
                }
            }
            Loader {
                Layout.fillWidth:true;active:section.index===3&&panel.visible&&section.open;visible:active
                sourceComponent:ColourMixer {
                objectName:"colour-mixer"
                state:panel.state
                onEdited:(name,value)=>panel.api.setColourParameter(name,value)
                onModeEdited:blackWhite=>panel.api.setColourOption("blackWhite",blackWhite?1:0)
                }
            }
            Loader {
                Layout.fillWidth:true;active:section.index===4&&panel.visible&&section.open;visible:active
                sourceComponent:ColumnLayout {
                GridLayout {
                    Layout.fillWidth:true;columns:2;columnSpacing:14;rowSpacing:14
                    Repeater {
                        model:4
                        delegate:ColourWheel {
                            property bool sliderResetEnabled: true
                            required property int index
                            objectName:"colour-wheel-"+index
                            Layout.fillWidth:true
                            title:[qsTr("Shadows"),qsTr("Midtones"),qsTr("Highlights"),qsTr("Global")][index]
                            hue:panel.state.grading[index].hue
                            saturation:panel.state.grading[index].saturation
                            luminance:panel.state.grading[index].luminance
                            onEdited:(h,s,l)=>panel.api.setColourWheel(index,h,s,l)
                        }
                    }
                }
                ParameterRows {Layout.fillWidth:true;keys:["gradingBlending","gradingBalance"]}
                }
            }
            ParameterRows {
                Layout.fillWidth:true;visible:section.index===5
                keys:section.index===5?["calibrationShadowTint","calibrationHue.0","calibrationSaturation.0","calibrationHue.1","calibrationSaturation.1","calibrationHue.2","calibrationSaturation.2"]:[]
            }
            Loader {
                Layout.fillWidth:true;active:section.index===6&&panel.visible&&section.open;visible:active
                sourceComponent:ColumnLayout {
                VRow {
                    label:qsTr("LUT file")
                    VSelect {
                        objectName:"colour-lut-select"
                        implicitWidth:170
                        value:panel.state.lutName?panel.state.lutName:qsTr("Unused")
                        options:[{id:"",label:qsTr("No LUT")}].concat(panel.api.lutLibrary.map(n=>({id:n,label:n})))
                        onPicked:id=>panel.api.setColourLut(id)
                    }
                }
                RowLayout {
                    Layout.fillWidth:true
                    VButton {
                        objectName:"colour-lut-import"
                        text:qsTr("Import .cube…");ghost:true
                        onClicked:panel.api.importLutDialog()
                    }
                    Item {Layout.fillWidth:true}
                }
                ParameterRows {Layout.fillWidth:true;keys:["lutStrength"]}
                VSeg {
                    options:[{id:"0",label:"Cineon"},{id:"1",label:"sRGB"},{id:"2",label:"PQ"}]
                    current:String(panel.state.lutInputSpace)
                    onPicked:id=>panel.api.setColourOption("lutInputSpace",Number(id))
                }
                Text {
                    Layout.fillWidth:true;text:qsTr("Imported .cube files are kept in runtime_local/luts in the program folder; exports use the same copy.")
                    color:Theme.t3;font.pixelSize:11;wrapMode:Text.WordWrap
                }
                }
            }
        }
    }
}
