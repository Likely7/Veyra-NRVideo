import QtQuick
import QtTest
import Veyra

Item {
    id: root
    width: 1000
    height: 680

    QtObject {
        id: veyra
        property bool hasSource: true
        property bool isCapture: false
        property bool running: true
        property bool paused: false
        property bool failed: false
        property bool captureRecovering: false
        property real duration: 120
        property real progress: 0.25
        property real volume: 0.8
        readonly property real maximumVolume: 3
        property real playbackRate: 1
        property int previewRotation: 0
        property int thumbnailGeneration: 0
        property string sourceKind: "url"
        property string sourceName: "网络视频 · Bilibili 4K Demo"
        property string sourceSummary: "3840x2160"
        property string positionText: "0:30"
        property string durationText: "2:00"
        property string currentPresetName: "Default"
        property int subtitlePrimary: -1
        property int selectedAudioTrack: -1
        property bool gameSubEnabled: false
        property string gameSubStatus: ""
        property string gameSubDatabaseName: ""
        property var presets: []
        property var scenarioPresets: []
        property var subtitleTracks: []
        property var audioTracks: []
        property var preferences: ({ networkTimeshift: 0 })
        property var playlist: ({ count: 1, currentIndex: 0 })
        property var ps5: ({ canEndStream: false, ending: false })
        property var liveTimeshift: ({ enabled: false, available: false, start: 0, end: 0 })
        property bool timelineSeekable: true
        property bool danmakuEnabled: true
        property int pickedQuality: -1
        property int onlineSettingsOpened: 0
        property int onlineResolveCanceled: 0
        property int onlineRetried: 0
        property int onlineErrorDismissed: 0
        property var onlineStreamState: ({
            active: true,
            resolving: false,
            resolveStatus: "",
            platform: "bilibili",
            platformLabel: "B站视频",
            lastUrl: "",
            lastPlatformLabel: "",
            lastError: "",
            failed: false,
            canRetry: false,
            qualityIndex: 0,
            qualityLabel: "4K 超清 · HDR · HEVC",
            qualityBadge: "4K HDR",
            hasDanmaku: true,
            qualities: [
                { index: 0, id: "bili-125", label: "4K 超清 · HDR · HEVC", badge: "4K HDR", videoCodec: "HEVC", audioCodec: "FLAC", hdr: true, dolbyVision: false, selected: true },
                { index: 1, id: "bili-116", label: "1080P60 高帧率 · AVC", badge: "1080P60", videoCodec: "AVC", audioCodec: "AAC", hdr: false, dolbyVision: false, selected: false }
            ]
        })
        function classifyOnlineUrl(url) {
            const s = String(url || "").trim()
            if (s.indexOf("bilibili.com/video/BV") >= 0) return { supported: true, platform: "bilibili", platformLabel: "B站视频", hint: "支持原生直连增强播放" }
            if (s.indexOf("youtube.com/watch") >= 0 || s.indexOf("youtu.be/") >= 0) return { supported: true, platform: "youtube", platformLabel: "YouTube", hint: "支持直连增强播放" }
            if (s.indexOf("twitch.tv/") >= 0) return { supported: true, platform: "twitch", platformLabel: "Twitch 直播", hint: "支持低延迟直连增强播放" }
            return { supported: false }
        }
        function openNetworkAddress(url) { return String(url || "").trim().length > 0 }
        function openOnlineSettings() { onlineSettingsOpened += 1 }
        function cancelOnlineResolve() { onlineResolveCanceled += 1 }
        function retryLastOnlineStream() { onlineRetried += 1; return true }
        function dismissOnlineError() { onlineErrorDismissed += 1 }
        function selectOnlineQuality(idx) { pickedQuality = idx; return true }
        function setPreference(k, v) { const next = Object.assign({}, preferences); next[k] = v; preferences = next; return true }
        function importM3uFileDialog() {}
        function timelineSeconds(f) { return duration * f }
        function seekTo(s) {}
        function seekBy(s) {}
        function togglePlayPause() {}
        function formatTime(s) { return "0:00" }
        function logUi(c, t) {}
    }

    Item {
        id: host
        anchors.fill: parent
        property string dialog: ""
        property real motionScale: 1
        function close() { host.dialog = "" }
    }

    NetworkSourceDialog {
        id: networkDialog
        dialogHost: host
        instantTransition: true
    }

    CineBar {
        id: cineBar
        x: 40; y: 380; width: 880
        height: implicitHeight
    }

    TestCase {
        name: "OnlineStreamUi"
        when: windowShown

        function findObj(obj, name) {
            if (!obj) return null
            if (obj.objectName === name) return obj
            if (obj.data) {
                for (let i = 0; i < obj.data.length; ++i) {
                    const hit = findObj(obj.data[i], name)
                    if (hit) return hit
                }
            }
            if (obj.children) {
                for (let i = 0; i < obj.children.length; ++i) {
                    const hit = findObj(obj.children[i], name)
                    if (hit) return hit
                }
            }
            return null
        }

        function test_networkDialogDetectsPlatforms() {
            host.dialog = "network"
            const address = findObj(networkDialog, "network-address")
            const banner = findObj(networkDialog, "network-online-banner")
            const tag = findObj(networkDialog, "network-online-platform-tag")
            verify(address !== null && banner !== null && tag !== null)

            address.text = "https://example.invalid/plain.mkv"
            tryCompare(banner, "visible", false)

            address.text = "https://www.bilibili.com/video/BV1xx411c7mD"
            tryCompare(banner, "visible", true)
            compare(tag.text, "B站视频")

            address.text = "https://youtu.be/dQw4w9WgXcQ"
            tryCompare(tag, "text", "YouTube")

            address.text = "https://www.twitch.tv/shroud"
            tryCompare(tag, "text", "Twitch 直播")

            const biliBtn = findObj(networkDialog, "network-bili-login")
            const toolsBtn = findObj(networkDialog, "network-online-tools")
            verify(biliBtn !== null && toolsBtn !== null)
            const beforeOpen = veyra.onlineSettingsOpened
            biliBtn.clicked()
            compare(veyra.onlineSettingsOpened, beforeOpen + 1)
            compare(host.dialog, "")
        }

        function test_cineBarOnlineQualityAndDanmakuControls() {
            const pill = findObj(cineBar, "cine-online-quality")
            const dmBtn = findObj(cineBar, "cine-danmaku-toggle")
            verify(pill !== null && dmBtn !== null)
            compare(pill.visible, true)
            compare(dmBtn.visible, true)

            compare(veyra.danmakuEnabled, true)
            dmBtn.tapped()
            compare(veyra.danmakuEnabled, false)
            dmBtn.tapped()
            compare(veyra.danmakuEnabled, true)

            const menu = findObj(cineBar, "cine-online-quality-menu")
            verify(menu !== null)
            compare(menu.items.length, 2)
            menu.picked(1, menu.items[1])
            compare(veyra.pickedQuality, 1)
        }

        function test_networkDialogFailurePrefillAndRetry() {
            const address = findObj(networkDialog, "network-address")
            const errBanner = findObj(networkDialog, "network-online-error")
            const retryBtn = findObj(networkDialog, "network-online-retry")
            verify(address !== null && errBanner !== null && retryBtn !== null)

            address.text = ""
            veyra.onlineStreamState = Object.assign({}, veyra.onlineStreamState, {
                active: false,
                failed: true,
                canRetry: true,
                lastUrl: "https://www.youtube.com/watch?v=tO01J-M3g0U",
                lastPlatformLabel: "YouTube",
                lastError: "无法连接到服务器或地址不可用"
            })
            host.dialog = "network"
            tryCompare(address, "text", "https://www.youtube.com/watch?v=tO01J-M3g0U")
            tryCompare(errBanner, "visible", true)

            const beforeRetry = veyra.onlineRetried
            retryBtn.clicked()
            compare(veyra.onlineRetried, beforeRetry + 1)
            compare(host.dialog, "")
        }
    }
}
