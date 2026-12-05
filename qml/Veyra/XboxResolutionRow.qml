import QtQuick

VRow {
    id: resolutionRow
    required property var xboxModel
    label: qsTr("Stream resolution")
    hint: qsTr("Reconnect to apply. 1440p requires an Xbox Series X|S with supported firmware and its display set to 1440p or 4K. Stream statistics show the decoded resolution.")
    VSelect {
        objectName: "xbox-stream-resolution"
        implicitWidth: 138
        value: resolutionRow.xboxModel?.state.resolution ? resolutionRow.xboxModel.state.resolution + "p" : qsTr("Auto")
        options: [{ id: "0", label: qsTr("Auto") }, { id: "1080", label: "1080p" }, { id: "1440", label: "1440p" }]
        onPicked: id => resolutionRow.xboxModel?.set("resolution", Number(id))
    }
}
