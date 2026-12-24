// network dialog: source/settings logic is owned by this component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DialogLayer {
    id: networkDialog
    objectName: "network-dialog"
    key: "network"
    glyph: "cast"
    title: qsTr("播放地址")
    sub: qsTr("支持 B站 / YouTube / Twitch 链接直连增强播放，以及 HTTP、HTTPS、RTSP、RTP、UDP 流和 M3U 频道表")
    dialogWidth: 660
    enterTriggersPrimary: true
    readonly property var detectedOnline: typeof veyra.classifyOnlineUrl === "function"
        ? veyra.classifyOnlineUrl(networkAddress.text)
        : ({ supported: false })
    readonly property var onlineState: veyra.onlineStreamState || ({})
    onOpened: Qt.callLater(() => {
        if (!networkDialog.shown) return
        const remembered = (networkDialog.onlineState && networkDialog.onlineState.lastUrl) || ""
        if (remembered.length > 0 && (networkAddress.text.trim().length === 0 || networkDialog.onlineState.failed === true)) {
            networkAddress.text = remembered
        }
        networkAddress.focusEditor()
    })
    Connections {
        target: veyra
        ignoreUnknownSignals: true
        function onNavigate(page) {
            if (networkDialog.shown && page === "settings-online") dialogHost.close()
        }
    }
    actions: [{label:qsTr("取消")},{label:qsTr("打开"),primary:true,icon:"play"}]
    onActionTriggered: label => {
        if(label!==qsTr("打开")){dialogHost.close();return}
        if(veyra.openNetworkAddress(networkAddress.text))dialogHost.close()
    }
    DialogTextField {
        id: networkAddress
        objectName: "network-address"
        Layout.fillWidth: true
        placeholder: "https://www.bilibili.com/video/BV… / https://youtu.be/… / https://twitch.tv/… / rtsp://…"
    }
    Rectangle {
        id: onlineDetectBanner
        objectName: "network-online-banner"
        visible: networkDialog.detectedOnline && networkDialog.detectedOnline.supported === true
        Layout.fillWidth: true
        implicitHeight: bannerRow.implicitHeight + 16
        radius: 10
        color: Theme.tint(Theme.light ? 0.06 : 0.08)
        border.width: 1
        border.color: Theme.accent
        RowLayout {
            id: bannerRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.margins: 10
            spacing: 8
            VTag {
                objectName: "network-online-platform-tag"
                kind: "acc"
                text: (networkDialog.detectedOnline && networkDialog.detectedOnline.platformLabel) || ""
            }
            Text {
                Layout.fillWidth: true
                text: (networkDialog.detectedOnline && networkDialog.detectedOnline.hint) || ""
                wrapMode: Text.Wrap
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: 12
            }
        }
    }
    Rectangle {
        id: onlineErrorBanner
        objectName: "network-online-error"
        visible: !!(networkDialog.onlineState && networkDialog.onlineState.failed && networkDialog.onlineState.lastError)
        Layout.fillWidth: true
        implicitHeight: errorRow.implicitHeight + 16
        radius: 10
        color: Theme.errGlow
        border.width: 1
        border.color: Theme.err
        RowLayout {
            id: errorRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.margins: 10
            spacing: 8
            VTag {
                kind: "err"
                text: (networkDialog.onlineState && networkDialog.onlineState.lastPlatformLabel) || qsTr("失败")
            }
            Text {
                Layout.fillWidth: true
                text: (networkDialog.onlineState && networkDialog.onlineState.lastError) || ""
                wrapMode: Text.Wrap
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: 12
            }
            VButton {
                objectName: "network-online-retry"
                primary: true
                iconName: "refresh"
                text: qsTr("重试")
                enabled: !!(networkDialog.onlineState && networkDialog.onlineState.canRetry)
                onClicked: {
                    if (typeof veyra.retryLastOnlineStream === "function" && veyra.retryLastOnlineStream()) {
                        dialogHost.close()
                    }
                }
            }
        }
    }
    RowLayout {
        objectName: "network-online-resolving"
        visible: !!(networkDialog.onlineState && networkDialog.onlineState.resolving)
        Layout.fillWidth: true
        spacing: 8
        VSpinner { visible: true }
        Text {
            Layout.fillWidth: true
            text: (networkDialog.onlineState && networkDialog.onlineState.resolveStatus) || qsTr("正在解析在线视频…")
            color: Theme.t2
            font.family: Theme.fontUi
            font.pixelSize: 12
            elide: Text.ElideRight
        }
        VButton {
            objectName: "network-online-cancel"
            ghost: true
            text: qsTr("取消解析")
            onClicked: if (typeof veyra.cancelOnlineResolve === "function") veyra.cancelOnlineResolve()
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Text {
            Layout.fillWidth: true
            text: qsTr("支持 B站/YouTube/Twitch 直连增强，也支持直接媒体流与 M3U 频道表。RTP 和 UDP 地址需要包含端口。")
            wrapMode: Text.Wrap
            color: Theme.t3
            font.family: Theme.fontUi
            font.pixelSize: 12
        }
        VButton {
            objectName: "network-bili-login"
            ghost: true
            text: qsTr("B站扫码登录")
            iconName: "scan"
            onClicked: {
                dialogHost.close()
                if (typeof veyra.openOnlineSettings === "function") veyra.openOnlineSettings()
            }
        }
        VButton {
            objectName: "network-online-tools"
            ghost: true
            text: qsTr("在线解析组件")
            iconName: "globe"
            onClicked: {
                dialogHost.close()
                if (typeof veyra.openOnlineSettings === "function") veyra.openOnlineSettings()
            }
        }
        VButton {
            objectName: "network-import-m3u"
            text: qsTr("导入本地 M3U")
            iconName: "tv"
            onClicked: {
                dialogHost.close()
                veyra.importM3uFileDialog()
            }
        }
    }
    VRow {
        label: qsTr("直播时移")
        hint: qsTr("保留最近的直播内容。最多使用 256 MiB 内存，高码率时可回看时间会缩短。")
        VSeg {
            objectName: "network-timeshift"
            options: [{id:"0",label:qsTr("关闭","off")},{id:"60",label:qsTr("1 分钟")},
                      {id:"120",label:qsTr("2 分钟")},{id:"300",label:qsTr("5 分钟")}]
            current: String(veyra.preferences.networkTimeshift || 0)
            onPicked: id => veyra.setPreference("networkTimeshift", Number(id))
        }
    }
}
