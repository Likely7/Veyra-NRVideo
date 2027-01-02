// G1.6: component smoke tests through Qt Quick Test (tests/qml/quick/tst_*.qml).
// The test source and Veyra module are resolved from the executable's staging
// directory. This prevents a staging run from silently reading the source tree.
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QQmlEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QtQml/qqml.h>
#include <QtQuickTest/quicktest.h>
#include <QGuiApplication>
#include <QTest>
#include <QWindow>
#include <QScreen>
#include <QPixmap>
#include "veyra/ui/UiLanguage.h"

// Quick Test's keyClick targets its QQuickView host. Multi-window ownership
// tests need events delivered to the actual focused QML Window instead.
class ActiveWindowKeys : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE bool focused(QObject* window) { return QGuiApplication::focusWindow() == window; }
    Q_INVOKABLE bool savePresented(QObject* object,const QString& path) {
        auto* window=qobject_cast<QWindow*>(object);
        if(!window||!window->screen())return false;
        // Read already presented pixels, without triggering a fresh QML render.
        const auto image=window->screen()->grabWindow(window->winId());
        return !image.isNull()&&image.save(path);
    }
    Q_INVOKABLE bool press(int key) {
        auto* window = QGuiApplication::focusWindow();
        if (!window) return false;
        QTest::keyClick(window, Qt::Key(key));
        QCoreApplication::processEvents();
        return true;
    }
};

// Switches the interface language the way the bridge does (Preferences.cpp:
// i18n::apply, then setUiLanguage and retranslate), against the real catalog, so a
// test can check text in the longest translations. Tests switch back to zh-CN.
class TestLanguage : public QObject {
    Q_OBJECT
public:
    explicit TestLanguage(QQmlEngine* engine) : QObject(engine), engine_(engine) {}
    Q_INVOKABLE bool use(const QString& code) {
        const bool applied = veyra::ui::i18n::apply(code);
        engine_->setUiLanguage(code);
        engine_->retranslate();
        return applied || code == QStringLiteral("zh-CN");
    }
private:
    QQmlEngine* engine_;
};

class Setup : public QObject {
    Q_OBJECT
public slots:
    void qmlEngineAvailable(QQmlEngine* engine) {
        engine->rootContext()->setContextProperty(QStringLiteral("testWindowKeys"), new ActiveWindowKeys(engine));
        engine->rootContext()->setContextProperty(QStringLiteral("testLanguage"), new TestLanguage(engine));
        engine->rootContext()->setContextProperty(QStringLiteral("exportTestOutputDirectory"),qEnvironmentVariable("VEYRA_EXPORT_TEST_ARTIFACTS"));
        engine->addImportPath(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("qml")));
        // The registered inline NR card has the engine's creation context,
        // not the fixture item's lexical context. Supply its explicit UI-only
        // snapshot here. The separate real-player probes test the C++ bridge.
        QQmlComponent snapshot(engine);
        snapshot.setData(R"qml(import QtQml
QtObject {
    property var effectCapabilities: ({nr2:{available:true},nr3:{available:true},nr4:{available:true}})
    property var nrRuntimeChoices: [{id:"2",label:"RTX 20–50 · SF 310.9.16"},{id:"3",label:"RTX 50 · NVIDIA original"},{id:"4",label:"RX 7000 · RedDuke (experimental)"}]
    property var nrLayers: [{index:1}]
    property int nrLabPreviewMode: 0
    property var labEdit: ({})
    property bool paused: false
    property bool isImage: false
    signal nrLabPreviewChanged()
    function nrModelLabStatus(model) { return "Stock " + model }
    // Committed lab values by axis id; the axes read them back like the bridge.
    property var labValues: ({})
    function nrModelLabAxes(index, model) {
        if (index !== 1) return []
        const base = model === 2 ? 437 : 143
        return Array.from({length: model === 2 ? 86 : 168}, (_, i) => ({id:base+i, key:"axis-"+(base+i),
            label:"Fixture axis " + (base+i), group:i%7, minimum:0, maximum:2, neutral:1,
            value:labValues[base+i] ?? 1, supported:true}))
    }
    function storeLabValues(edits) {
        const next = Object.assign({}, labValues)
        for (const e of edits) next[e.id] = e.value
        labValues = next
    }
    // Like the bridge, every committed lab edit (live previews included) announces
    // new NR layers, so the editors refresh while a slider is still held.
    function setNrModelLabAxis(index, model, id, value) {
        labEdit = {index:index, model:model, id:id, value:value}
        storeLabValues([{id:id, value:value}])
        nrLayers = nrLayers.slice()
        return true
    }
    property var labBatches: []
    function setNrModelLabAxesBatch(index, model, edits, preview) {
        labBatches = labBatches.concat([{index:index, model:model, edits:edits, preview:preview === true}])
        storeLabValues(edits)
        nrLayers = nrLayers.slice()
        return true
    }
    property int nrMotionSource: 1
    property string nrAutoStatus: ""
    property var nodeTimings: ({})
    property var preferences: ({exportStopsPlayback:false})
    property bool hasCaptureSession: false
    property string captureSessionSummary: ""
    property string remotePlayHost: ""
    property var ps5: ({available:false, active:false, canEndStream:false, canStandby:false, ending:false, endMessage:"", mic:false, micMuted:false, connection:"local", psnDuid:""})
    property var psn: null
    property var ps5LoginPrompt: ({})
    function ps5EndStream(standby) { return false }
    function ps5CancelLoginPin(requestId) { return false }
    function ps5ToggleMicMute() {}
    property var ps5Control: ({enabled:false})
    property var lastSource: ({})
    property var recentFiles: []
    property string homeOpenAction: ""
    function openCaptureDialog() { homeOpenAction = "capture" }
    function openXboxDialog() { homeOpenAction = "xbox" }
    property QtObject liveTranslation: QtObject {
        property bool supported: true
        property bool screenTextSupported: true
        property int screenRegion: 0
        property rect customRegion: Qt.rect(0.08, 0.70, 0.84, 0.27)
        property string screenReading: ""
        property int screenWords: 0
        property bool windowsCaptionsSupported: true
        property int recognitionSource: 0
        property int recognitionModel: 0
        property int recognitionThreads: 0
        property int recognitionEffectiveThreads: 3
        property string recognitionStatus: ""
        property string recognitionDirectory: "test/live-asr"
        property string recognitionInstallLayout: recognitionModel === 0
            ? "models/parakeet-tdt-0.6b-v2-int8/encoder.int8.onnx"
            : "models/whisper-large-v3-turbo-int8/turbo-tokens.txt"
        property int recognitionOpenCount: 0
        property bool recognitionInstalled: false
        property bool recognitionDownloading: false
        property real recognitionProgress: 0
        property real recognitionBytes: 489155614
        property real recognitionRtf: 0
        property real averageTranslationMs: 0
        property int skippedSentences: 0
        function downloadRecognitionModel() { recognitionDownloading = true }
        function openRecognitionDirectory() { recognitionOpenCount += 1; return true }
        function cancelRecognitionDownload() { recognitionDownloading = false }
        function deleteRecognitionModel() { recognitionInstalled = false }
        function openWindowsCaptions() {}
        property bool enabled: false
        property int provider: 0
        property string sourceLanguage: ""
        property string targetLanguage: "en"
        property bool showOriginal: true
        property bool useGpu: true
        property bool modelInstalled: false
        property bool downloading: false
        property real downloadProgress: 0
        property real downloadBytes: 1155212906
        property string apiBase: ""
        property string apiModel: ""
        property string status: ""
        function downloadModel() { downloading = true }
        function cancelModelDownload() { downloading = false }
    }
    property real playbackRate: 1
    property real volume: 1
    readonly property real maximumVolume: 3
    property bool muted: false
    property var audioTracks: []
    property var audioDevices: []
    property string audioOutputStatus: ""
    property string captureAudioInputStatus: ""
    property int audioSyncMode: 0
    property bool audioSyncLive: false
    property int audioOffsetMs: 0
    property bool audioSkewKnown: false
    function refreshAudioDevices() {}
    property var browserSound: ({ state: "idle" })
    property int browserSoundReads: 0
    function browserSoundState() { ++browserSoundReads; return browserSound }
    property real duration: 100
    property bool hasSource: true
    property bool isCapture: false
    property bool openingSource: false
    property string sourceKind: "screen"
    property int sourceWidth: 1000
    property int sourceHeight: 500
    property string statusText: ""
    property string runStatus: ""
    property string runStatusLevel: "idle"
    property string runStatusDetail: ""
    property string runStatusAction: ""
    property string runStatusHint: ""
    property string fgDowngradeLabel: ""
    property bool fgOverBudget: false
    property var scenarioPresets: []
    property real viewZoom: 1.0
    property real viewPanX: 0.5
    property real viewPanY: 0.5
    property bool srActive: false
    property bool srUnscaled4kNotice: false
    property int videoSrQuality: 2
    property bool dualSrEnabled: false
    property int dualSrQuality: 2
    property int srTargetIndex: 2
    property bool srTargetFollowDisplay: false
    property int srMotionSource: 0
    property int srOutput: 0
    property bool smartSr: false
    property string smartSrStatus: ""
    property int srPrescale: 3
    property int dualSrTargetIndex: 2
    property int fsrSrSharpness: 0
    property int fsrSrVersion: 0
    property string fsrSrProviderText: ""
    property var srBackendChoices: [{id:"rtx",label:"RTX VSR"},{id:"rtx-db",label:"1:1 AI 去模糊"},{id:"5",label:"FSR"}]
    function srAlgorithmOf(q) {
        if (q >= 12 && q <= 15) return "rtx-db"
        if (q >= 1 && q <= 4) return "rtx"
        return String(q)
    }
    function srTierOf(q) {
        if (q >= 12 && q <= 15) return q - 12
        if (q >= 1 && q <= 4) return q - 1
        return 0
    }
    function srTierChoices(q) { return [{id:"0",label:"低"},{id:"1",label:"中"},{id:"2",label:"高"},{id:"3",label:"超高"}] }
    function srQualityFor(alg, tier) {
        if (alg === "rtx-db") return 12 + tier
        if (alg === "rtx") return 1 + tier
        return Number(alg)
    }
    property int vsrStrength: 100
    property int nisSharpness: 25
    property bool nrActive: false
    property bool fgActive: false
    property bool applying: false
    property string backendWarning: ""
    property string flowBackend: ""
    property var dlssSrModelChoices: [{id:"0",label:"DLSS 4 · K"},{id:"1",label:"DLSS 4.5 · M"},{id:"2",label:"DLSS 4.5 · L"}]
    property var appliedCrop: ({})
    // Off by default, as before these existed: only the low latency test turns them on.
    property bool nvidiaLowLatencyAvailable: false
    property int nvidiaLowLatency: 0
    property string nvidiaPowerProfileMode: "auto"
    property bool nvidiaDrsRestartPending: false
    property int restartCalls: 0
    function restartApplication() { ++restartCalls }
    property int iptvHlgMode: 0
    property string fileColorSource: ""
    property bool running: false
    property string presentationStatus: ""
    signal settingsChanged()
    signal chainChanged()
    signal snapshotChanged()
    function nrAutoSelectionReason(index) { return "Auto is unavailable in this four-layer UI fixture" }
    function effectAvailability(id) { return effectCapabilities[id] || {available:true, reason:""} }
    function resetNrLayer(index) {}
    function setPreference(key, value) {
        const copy = Object.assign({}, preferences)
        copy[key] = value
        preferences = copy
        return true
    }
    function logUi(category, text) {}
    function observeHdrCoverage(on) {}
    function applyScreenCrop(left, top, right, bottom) {
        appliedCrop = {left, top, right, bottom}
        return true
    }
    function applyFgDowngrade() { return true }
    function enableSmartSrOneClick() {}
    function enableDeblurSrOneClick() {}
    function applyScenarioPreset(id) { return true }
    function applyQuickCropPreset(id) {}
    function resetPreviewView() {}
    function openAudioDialog() {}
    function openSubtitleDialog() {}
    function playAdjacentTrack(delta) { return false }
    property bool m3uBusy: false
    property int m3uFileDialogs: 0
    property var m3uUrlImports: []
    property var playlist: ({count: 0, currentIndex: -1, groups: [], activeGroup: "", m3uSources: []})
    function importM3uFileDialog() { ++m3uFileDialogs }
    function importM3uUrl(url) { m3uUrlImports = m3uUrlImports.concat([url]); return true }
    function refreshM3uSource(id) { return true }
    function removeM3uSource(id) { return true }
    property string fgEffectiveBadge: ""
    property string fgEffectiveDetail: ""
    property var rifeDownload: ({ready: false, downloading: false, progress: 0, status: ""})
    function downloadRife() {}
    function cancelRifeDownload() {}
    property var onlineStreamState: ({active: false, resolving: false, resolveStatus: "", platform: "", platformLabel: "", sourceUrl: "", title: "", author: "", isLive: false, qualityIndex: 0, qualityLabel: "", qualityBadge: "", qualities: [], notice: "", lastUrl: "", lastPlatformLabel: "", lastError: "", failed: false, canRetry: false, hasDanmaku: false})
    property var bilibiliAuth: ({loggedIn: false, username: "", uid: "", isVip: false, vipLabel: "", qrActive: false, qrState: "idle", qrImage: "", qrMessage: ""})
    property var onlineResolverTools: ({rootDir: "", ytdlpInstalled: false, ytdlpPath: "", ytdlpManaged: false, ytdlpCustom: "", denoInstalled: false, denoPath: "", denoManaged: false, denoCustom: "", streamlinkInstalled: false, streamlinkPath: "", streamlinkManaged: false, streamlinkCustom: "", allReady: false, busy: false, percent: 0, status: ""})
    property bool danmakuEnabled: true
    property int selectedOnlineQualityIndex: -1
    property int onlineSettingsOpened: 0
    property int onlineResolveCanceled: 0
    property int onlineRetried: 0
    property int onlineErrorDismissed: 0
    function classifyOnlineUrl(url) {
        const s = String(url || "").trim()
        if (s.indexOf("bilibili.com/video/BV") >= 0) return {supported: true, platform: "bilibili", platformLabel: "B站视频", hint: "支持原生直连增强播放", isLive: false, needsResolver: false, needsBiliLogin: true}
        if (s.indexOf("youtube.com/watch") >= 0 || s.indexOf("youtu.be/") >= 0) return {supported: true, platform: "youtube", platformLabel: "YouTube", hint: "支持直连增强播放", isLive: false, needsResolver: false, needsBiliLogin: false}
        if (s.indexOf("twitch.tv/") >= 0) return {supported: true, platform: "twitch", platformLabel: "Twitch 直播", hint: "支持低延迟直连增强播放", isLive: true, needsResolver: false, needsBiliLogin: false}
        return {supported: false}
    }
    function openNetworkAddress(url) { return String(url || "").trim().length > 0 }
    function cancelOnlineResolve() { onlineResolveCanceled += 1 }
    function retryLastOnlineStream() { onlineRetried += 1; return true }
    function dismissOnlineError() { onlineErrorDismissed += 1 }
    function selectOnlineQuality(idx) { selectedOnlineQualityIndex = idx; return true }
    function startBilibiliQrLogin() {}
    function cancelBilibiliQrLogin() {}
    function logoutBilibili() {}
    function refreshOnlineResolverTools() {}
    function installOnlineResolverTools() {}
    function cancelOnlineResolverInstall() {}
    function chooseOnlineToolPath(id) {}
    function clearOnlineToolPath(id) {}
    function openOnlineSettings() { onlineSettingsOpened += 1 }
})qml", QUrl());
        auto* model = snapshot.create(engine->rootContext());
        if (!model) qFatal("Cannot create explicit component snapshot: %s", qPrintable(snapshot.errorString()));
        model->setParent(engine);
        engine->rootContext()->setContextProperty(QStringLiteral("veyra"), model);
        qmlRegisterType(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("qml/Veyra/NrLayerEditor.qml"))), "VeyraTest", 1, 0, "NrLayerEditor");
        // ProPage is private to the production shell's directory, not exported
        // by Veyra/qmldir. Register it only here to test its real inline controls.
        qmlRegisterType(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("qml/Veyra/ProPage.qml"))), "VeyraTest", 1, 0, "ProPage");
        qmlRegisterType(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("qml/Veyra/HomePage.qml"))), "VeyraTest", 1, 0, "HomePage");
        qmlRegisterType(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("qml/Veyra/Ps5SourceDialog.qml"))), "VeyraTest", 1, 0, "Ps5SourceDialog");
        qmlRegisterType(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("qml/Veyra/ExportPage.qml"))), "VeyraTest", 1, 0, "ExportPage");
        qmlRegisterType(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("qml/Veyra/NvidiaLowLatencyEditor.qml"))), "VeyraTest", 1, 0, "NvidiaLowLatencyEditor");
        qmlRegisterType(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("qml/Veyra/TopDock.qml"))), "VeyraTest", 1, 0, "TopDock");
        qmlRegisterType(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("qml/Veyra/SrStageEditor.qml"))), "VeyraTest", 1, 0, "SrStageEditor");
    }
};

int main(int argc, char** argv) {
    const QString applicationDirectory = QFileInfo(QString::fromLocal8Bit(argv[0])).absolutePath();
    const QString sourceDirectory = QDir(applicationDirectory).filePath(QStringLiteral("qml-tests"));
    if (!QFileInfo::exists(QDir(sourceDirectory).filePath(QStringLiteral("tst_components.qml")))) {
        fprintf(stderr, "missing staged Qt Quick Test source directory: %s\n", qPrintable(sourceDirectory));
        return 2;
    }
    const QByteArray sourceDirectoryBytes = sourceDirectory.toLocal8Bit();
    Setup setup;
    return quick_test_main_with_setup(argc, argv, "veyra_qml_quick_tests", sourceDirectoryBytes.constData(), &setup);
}

#include "QuickSmokeTests.moc"
