// One-click adaptation inside the capture dialog: capture plans for the selected card and the monitor
// (veyra.captureAutoAdapt, planner in include/veyra/source/CaptureAutoAdapt.h). Applying a
// plan writes format, color and de-duplication together; the user then presses to connect and get started.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: panel
    objectName: "capture-auto-adapt"
    Layout.fillWidth: true
    spacing: 8
    property bool open: false
    // 0 unknown, 1 stable 60 fps, 2 stable 30, 3 30 fps that drops (CaptureAdaptGame).
    property int game: 2
    // With two or more cards the user picks one first (once per opening).
    property bool deviceChosen: false
    property int revision: 0
    readonly property var result: { revision; return open ? veyra.captureAutoAdapt(game) : ({}) }
    // Real cards only (virtual cameras from OBS, Veyra or streaming tools are not capture cards);
    // all devices when the machine has no real one.
    readonly property var realDevices: veyra.captureDevices.filter(d => !d.virtual)
    readonly property var pickList: realDevices.length ? realDevices : veyra.captureDevices
    readonly property int deviceCount: pickList.length
    readonly property bool chooseDevice: open && deviceCount >= 2 && !deviceChosen
    // One real card: select it without asking.
    function autoPick() {
        if (open && pickList.length === 1 && String(veyra.captureDeviceId) !== String(pickList[0].id)) {
            veyra.captureDeviceId = pickList[0].id
            deviceChosen = true
        }
    }
    onPickListChanged: autoPick()
    readonly property var plans: result.plans || []
    visible: open
    onOpenChanged: if (open) { deviceChosen = false; revision++; autoPick() }
    Connections { target: veyra; function onCaptureChanged() { if (panel.open) panel.revision++ } }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: body.implicitHeight + 24
        radius: 12
        color: Theme.card2
        border.width: 1
        border.color: Theme.stroke2

        ColumnLayout {
            id: body
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    text: qsTr("One-click setup")
                    color: Theme.t1
                    font.family: Theme.fontUi; font.pixelSize: Theme.fsH3; font.weight: Font.DemiBold
                }
                Item { Layout.fillWidth: true }
                VButton {
                    objectName: "capture-auto-adapt-close"
                    ghost: true; icon: true; iconName: "x"; tip: qsTr("Collapse")
                    onClicked: panel.open = false
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("Suggests capture plans from this card’s formats and your monitor. MJPEG is avoided and 60 fps capture preferred; then press “Connect and start”.")
                color: Theme.t2
                font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
            }

            // Step 1 (two or more cards): pick the card to adapt.
            ColumnLayout {
                visible: panel.chooseDevice
                Layout.fillWidth: true
                spacing: 6
                Text {
                    text: qsTr("%1 capture cards found — pick the one to set up first:").arg(panel.deviceCount)
                    color: Theme.t1
                    font.family: Theme.fontUi; font.pixelSize: Theme.fsBody
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: panel.chooseDevice ? panel.pickList : []
                        VButton {
                            required property var modelData
                            objectName: "capture-auto-adapt-device"
                            text: modelData.label
                            primary: String(modelData.id) === String(veyra.captureDeviceId)
                            maxTextWidth: 260
                            onClicked: { veyra.captureDeviceId = modelData.id; panel.deviceChosen = true; panel.revision++ }
                        }
                    }
                }
            }

            // Step 2: environment, game type and the plans.
            ColumnLayout {
                visible: !panel.chooseDevice
                Layout.fillWidth: true
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: qsTr("Capture card: ") + (veyra.captureDeviceLabel || "—")
                        color: Theme.t1
                        font.family: Theme.fontUi; font.pixelSize: Theme.fsBody
                    }
                    VButton {
                        objectName: "capture-auto-adapt-switch-device"
                        visible: panel.deviceCount >= 2
                        ghost: true
                        text: qsTr("Another card")
                        onClicked: panel.deviceChosen = false
                    }
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: qsTr("Monitor: ") + (panel.result.display ? panel.result.display.label : "—")
                    color: Theme.t2
                    font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                }
                Text {
                    Layout.fillWidth: true
                    visible: !!panel.result.ready
                    wrapMode: Text.WordWrap
                    text: qsTr("Recognised as: ") + (panel.result.tierLabel || "")
                    color: Theme.t2
                    font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                }
                Text {
                    Layout.topMargin: 4
                    text: qsTr("Game frame rate (sets duplicate-frame removal)")
                    color: Theme.t1
                    font.family: Theme.fontUi; font.pixelSize: Theme.fsBody
                }
                VSeg {
                    objectName: "capture-auto-adapt-game"
                    options: [{id: "2", label: qsTr("Steady 30 fps")}, {id: "3", label: qsTr("30 fps with drops")},
                              {id: "1", label: qsTr("60 fps")}, {id: "0", label: qsTr("Not sure")}]
                    current: String(panel.game)
                    onPicked: id => panel.game = Number(id)
                }
                RowLayout {
                    visible: !!panel.result.busy
                    spacing: 6
                    VSpinner {}
                    Text {
                        text: qsTr("Reading the formats this card supports…")
                        color: Theme.t2
                        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                    }
                }
                DialogNote {
                    visible: !panel.result.busy && !panel.result.ready
                    text: veyra.captureDevices.length === 0 ? qsTr("No capture device detected")
                                                            : qsTr("This card’s formats have not been read yet: press “Refresh devices” above and try again")
                }
                DialogNote {
                    visible: !!panel.result.ready && panel.plans.length === 0
                    text: qsTr("This card reports no usable capture format; check the driver or try another port")
                }

                Repeater {
                    model: panel.result.ready ? panel.plans : []
                    Rectangle {
                        id: card
                        required property var modelData
                        required property int index
                        objectName: "capture-auto-adapt-plan-" + modelData.id
                        Layout.fillWidth: true
                        implicitHeight: cardBody.implicitHeight + 20
                        radius: 10
                        color: modelData.selected ? Theme.accentSoft : Theme.card3
                        border.width: 1
                        border.color: modelData.selected ? Theme.accent : Theme.stroke
                        opacity: modelData.available ? 1 : 0.6
                        ColumnLayout {
                            id: cardBody
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Text {
                                    text: card.modelData.title
                                    color: Theme.t1
                                    font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold
                                }
                                Repeater {
                                    model: card.modelData.tags
                                    VTag {
                                        required property var modelData
                                        required property int index
                                        text: modelData
                                        kind: index === 0 && card.modelData.recommended ? "acc"
                                              : modelData === qsTr("High latency") ? "warn" : ""
                                    }
                                }
                                Item { Layout.fillWidth: true }
                                VButton {
                                    objectName: "capture-auto-adapt-apply-" + card.modelData.id
                                    text: card.modelData.selected ? qsTr("Applied") : qsTr("Apply")
                                    primary: !card.modelData.selected && card.modelData.recommended
                                    enabled: card.modelData.available && !veyra.captureQueryBusy
                                    onClicked: veyra.applyCaptureAutoAdapt(card.modelData.key, card.modelData.colorSpace, card.modelData.contentRate)
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: card.modelData.format + "   ·   " + card.modelData.contentLabel
                                color: Theme.t1
                                font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                            }
                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: card.modelData.note
                                color: card.modelData.available ? Theme.t2 : Theme.warn
                                font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
                            }
                        }
                    }
                }
            }
        }
    }
}
