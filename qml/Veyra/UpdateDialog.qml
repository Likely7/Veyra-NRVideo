import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic

DialogLayer {
    id: dialog
    required property var update
    property bool exportRunning: false
    readonly property bool working: update.downloading || update.installing
    readonly property string detail: update.installing
        ? [qsTr("Verifying the update package"), qsTr("Extracting the update package"), qsTr("Checking installed files"), qsTr("Checking that the new version starts")][update.installStep]
        : update.downloading ? qsTr("Downloading update · %1%").arg(update.progress) : ""

    key: "update"
    objectName: "software-update-dialog"
    dialogWidth: 480
    minimumBodyWidth: 0
    glyph: "download"
    title: update.restarting ? qsTr("Restarting Veyra")
         : update.ready ? qsTr("Restart to finish updating")
         : update.installing ? qsTr("Installing update")
         : update.downloading ? qsTr("Downloading update")
         : qsTr("Software update")
    sub: update.targetVersion.length > 0 ? "Veyra " + update.targetVersion : ""
    actions: {
        if (update.installing || update.restarting) return []
        if (update.downloading) return [{label: qsTr("Cancel download")}]
        if (update.ready) return [
            {label: qsTr("Later")},
            {label: qsTr("Restart now"), primary: true, enabled: !exportRunning}
        ]
        const buttons = [{label: qsTr("Close")}]
        if (update.available) buttons.push({label: qsTr("Update now"), primary: true})
        return buttons
    }
    onActionTriggered: label => {
        if (label === qsTr("Cancel download")) {
            update.cancel()
            dialogHost.close()
        } else if (label === qsTr("Restart now")) {
            update.restart()
        } else if (label === qsTr("Update now")) {
            update.start()
        } else {
            dialogHost.close()
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 9

        RowLayout {
            Layout.fillWidth: true
            visible: dialog.working
            Text {
                Layout.fillWidth: true
                text: dialog.detail
                wrapMode: Text.WordWrap
                color: Theme.t2
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
            }
            Text {
                text: dialog.update.installing
                      ? qsTr("Step %1/%2").arg(dialog.update.installStep + 1).arg(4)
                      : dialog.update.sizeText
                color: Theme.t3
                font.family: Theme.fontMono
                font.pixelSize: 11
            }
        }

        Basic.ProgressBar {
            id: progress
            objectName: "software-update-progress"
            Layout.fillWidth: true
            visible: dialog.working
            from: 0
            to: dialog.update.installing ? 4 : 100
            value: dialog.update.installing ? dialog.update.installStep : dialog.update.progress
            Accessible.name: dialog.detail
            background: Rectangle {
                implicitHeight: 6
                radius: 3
                color: Theme.stroke2
            }
            contentItem: Item {
                Rectangle {
                    width: progress.visualPosition * parent.width
                    height: parent.height
                    radius: 3
                    color: Theme.accent
                }
            }
        }

        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.update.errorText.length > 0 ? dialog.update.errorText
                : dialog.update.restarting ? ""
                : dialog.update.ready && dialog.exportRunning ? qsTr("Restart when the export finishes")
                : dialog.update.ready ? qsTr("The update is installed. Restart Veyra to use the new version.")
                : dialog.update.available ? dialog.update.releaseNotes : ""
            color: Theme.t2
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
        }
    }
}
