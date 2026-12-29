#pragma once
// The QML front end's only view of the player.
//
// Design rules this file follows, all of them deliberate:
//
//   * QML never sees EngineController, D3D12, decoded frames or the audio
//     clock. It sees plain values and calls plain commands.
//   * The video is NOT part of the QML scene graph. It stays a native child
//     HWND with its own flip-model swapchain (measured in S3: 499/499 presents
//     at 0.205 ms while the QML scene animated at full panel rate). QML is drawn
//     around and above it. Compositing video into QML would cost exactly the
//     latency that is this product's advantage over OBS and PotPlayer.
//   * One timer drives updates, and it publishes only what changed: the facade
//     hands out a revision counter, so a 60 Hz tick does not mean 60 property
//     writes. This is what keeps the UI from becoming the latency bottleneck.
//
// Threading: every method here is called on the UI thread. Commands go through
// the facade, never executed inline, so a slow engine cannot block a frame of
// QML animation.
//
// Scope note: this exposes what the engine can actually do today. Playback
// speed measurement and requested file-preview rate are separate values.
#include "veyra/engine/Subtitles.h"
#include <QObject>
#include <QString>
#include <QRectF>
#include <QJsonObject>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

#include "veyra/engine/EffectChain.h"
#include "veyra/engine/ExportJobManager.h"
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/media/NetworkSettings.h"
#include "veyra/media/OnlineStream.h"
#include "veyra/ui/PlayerUiFacade.h"

class QQmlEngine;
class QJsonObject;
namespace veyra::ui {

class MoonlightModel;
class XboxModel;
class LiveTranslation;
class GameSubController;
class PlaybackServer;
class PerfDiagnostics;
enum class CaptureControlAction;
enum class CaptureControlResult;

class QmlPlayerBridge : public QObject {
    Q_OBJECT
    // --- professional-page readouts ---------------------------------------
    // Every one of these reports an engine value. Where the engine has no
    // measurement the getter says so. There is no "display fps": panel scanout
    // is not measured, and overlays such as RTSS also count Present calls, which
    // is the submit rate below (with its 1% low).
    // Automatic FG and Dolby Vision: automatic frame-generation multiplier and
    // the Dolby Vision follow / P7 composite switches.
    Q_PROPERTY(bool doviFollow READ doviFollow WRITE setDoviFollow NOTIFY settingsChanged)
    Q_PROPERTY(bool doviP7Compose READ doviP7Compose WRITE setDoviP7Compose NOTIFY settingsChanged)
    Q_PROPERTY(bool doviFollowAverage READ doviFollowAverage WRITE setDoviFollowAverage NOTIFY settingsChanged)
    Q_PROPERTY(QString outputSummary READ outputSummary NOTIFY mediaStateChanged)
    Q_PROPERTY(QVariantMap inputSignal READ inputSignal NOTIFY inputSignalChanged)
    Q_PROPERTY(QString previewSummary READ previewSummary NOTIFY telemetryChanged)
    Q_PROPERTY(QString srStageSummary READ srStageSummary NOTIFY mediaStateChanged)
    Q_PROPERTY(QString srStageNote READ srStageNote NOTIFY mediaStateChanged)
    // True when SR is enabled on a >=4K video source without enlargement, Smart SR, or 1:1 Deblur.
    Q_PROPERTY(bool srUnscaled4kNotice READ srUnscaled4kNotice NOTIFY mediaStateChanged)
    // Smart SR: what the running graph detected (empty when it does not run).
    Q_PROPERTY(QString smartSrStatus READ smartSrStatus NOTIFY mediaStateChanged)
    // The running graph detects render extents: list-mode anti-aliasing is behind SR.
    Q_PROPERTY(bool smartSrRunning READ smartSrRunning NOTIFY mediaStateChanged)
    Q_PROPERTY(bool fullscreenMemorySafe READ fullscreenMemorySafe NOTIFY mediaStateChanged)
    Q_PROPERTY(double queuedFrames READ queuedFrames NOTIFY telemetryChanged)
    Q_PROPERTY(bool queuedFramesKnown READ queuedFramesKnown NOTIFY telemetryChanged)
    Q_PROPERTY(int skippedFrames READ skippedFrames NOTIFY telemetryChanged)
    Q_PROPERTY(QString flowBackend READ flowBackend NOTIFY telemetryChanged)
    Q_PROPERTY(int opticalFlowChoice READ opticalFlowChoice NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList stageTimings READ stageTimings NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantList cpuTimings READ cpuTimings NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantMap nodeTimings READ nodeTimings NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantMap nodeAnchors READ nodeAnchors NOTIFY nodeAnchorsChanged)
    Q_PROPERTY(double stageBudgetMs READ stageBudgetMs NOTIFY telemetryChanged)
    // Existing measured enhancement-interval P95, NOT full-chain latency.
    Q_PROPERTY(double chainTotalMs READ chainTotalMs NOTIFY telemetryChanged)
    Q_PROPERTY(bool chainTotalMsKnown READ chainTotalMsKnown NOTIFY telemetryChanged)
    Q_PROPERTY(double scheduleP95Ms READ scheduleP95Ms NOTIFY telemetryChanged)

    // --- frame generation settings ----------------------------------------
    Q_PROPERTY(QString fgBackendName READ fgBackendName WRITE setFgBackendName NOTIFY settingsChanged)
    Q_PROPERTY(int vfgQuality READ vfgQuality WRITE setVfgQuality NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList vfgQualityChoices READ vfgQualityChoices NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(bool vfgPerfOptimized READ vfgPerfOptimized WRITE setVfgPerfOptimized NOTIFY settingsChanged)
    Q_PROPERTY(bool vfgPerfOptimizedLocked READ vfgPerfOptimizedLocked NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(bool vfgPerfOptimizedAvailable READ vfgPerfOptimizedAvailable NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(bool vfgPerfOptimizedActive READ vfgPerfOptimizedActive NOTIFY mediaStateChanged)
    Q_PROPERTY(int vfgFlowResolution READ vfgFlowResolution WRITE setVfgFlowResolution NOTIFY settingsChanged)
    Q_PROPERTY(int vfgHighFlowResolution READ vfgHighFlowResolution WRITE setVfgHighFlowResolution NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList fgBackendChoices READ fgBackendChoices NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(QVariantMap anrDownload READ anrDownload NOTIFY anrDownloadChanged)
    Q_PROPERTY(QVariantMap rifeDownload READ rifeDownload NOTIFY rifeDownloadChanged)
    Q_PROPERTY(QString fgProviderText READ fgProviderText NOTIFY fgChoicesChanged)
    Q_PROPERTY(int fgMaxMultiplier READ fgMaxMultiplier NOTIFY mediaStateChanged)
    Q_PROPERTY(bool fgEnabled READ fgEnabled WRITE setFgEnabled NOTIFY chainChanged)
    Q_PROPERTY(QString submitFpsLabel READ submitFpsLabel NOTIFY telemetryChanged)
    Q_PROPERTY(bool captureHalfRateSuggested READ captureHalfRateSuggested NOTIFY mediaStateChanged)
    Q_PROPERTY(QVariantList fgMultiplierChoices READ fgMultiplierChoices NOTIFY fgChoicesChanged)
    Q_PROPERTY(bool fgStrict READ fgStrict WRITE setFgStrict NOTIFY settingsChanged)
    Q_PROPERTY(bool fgLowQueue READ fgLowQueue WRITE setFgLowQueue NOTIFY settingsChanged)
    Q_PROPERTY(int nvidiaLowLatency READ nvidiaLowLatency WRITE setNvidiaLowLatency NOTIFY presentationChanged)
    Q_PROPERTY(bool nvidiaLowLatencyAvailable READ nvidiaLowLatencyAvailable NOTIFY effectCapabilitiesChanged)
    // In effect on the running presenter; nvidiaLowLatency is the saved request.
    Q_PROPERTY(bool nvidiaLowLatencyActive READ nvidiaLowLatencyActive NOTIFY perfChanged)
    Q_PROPERTY(int latencyProfile READ latencyProfile WRITE setLatencyProfile NOTIFY presentationChanged)

    // --- colour settings ---------------------------------------------------
    Q_PROPERTY(double colorExposure READ colorExposure WRITE setColorExposure NOTIFY settingsChanged)
    Q_PROPERTY(double colorContrast READ colorContrast WRITE setColorContrast NOTIFY settingsChanged)
    Q_PROPERTY(double colorSaturation READ colorSaturation WRITE setColorSaturation NOTIFY settingsChanged)
    Q_PROPERTY(double colorTemperature READ colorTemperature WRITE setColorTemperature NOTIFY settingsChanged)

    // --- shell preferences -------------------------------------------------
    // Kept by the facade so they survive a restart, and read by the shell.
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY settingsChanged)
    // Counts interface graphics devices recreated after a loss (a GPU reset, logs 56). VIcon
    // re-feeds its path when it changes: Qt 6.8.3's curve renderer leaves recreated nodes empty.
    Q_PROPERTY(int uiDeviceGeneration READ uiDeviceGeneration NOTIFY uiDeviceGenerationChanged)
    Q_PROPERTY(QString defaultPage READ defaultPage WRITE setDefaultPage NOTIFY settingsChanged)
    Q_PROPERTY(QString defaultPageLabel READ defaultPageLabel NOTIFY settingsChanged)
    // Used by the shell to open on the saved page. Set from the command line in
    // tests so a screenshot does not depend on clicking the dock.
    Q_PROPERTY(QString initialPage READ initialPage WRITE setInitialPage NOTIFY settingsChanged)
    // The page the shell is showing, pushed by the shell so a command can tell
    // where the user is: opening a file from home goes to the player, and
    // opening one from the professional page stays there.
    Q_PROPERTY(QString currentPage READ currentPage WRITE setCurrentPage NOTIFY settingsChanged)

    // --- settings-page reporting -------------------------------------------
    Q_PROPERTY(QString remotePlayState READ remotePlayState NOTIFY mediaStateChanged)
    // The loaded runtime components, as the engine reports them. A hand-written
    // list here could drift from what the package actually contains.
    Q_PROPERTY(QVariantList componentList READ componentList NOTIFY componentListChanged)
    Q_PROPERTY(QObject* updates READ updates CONSTANT)
    Q_PROPERTY(QObject* gameSubUpdates READ gameSubUpdates CONSTANT)
    // 设置 → 关于 → 性能诊断 (PerfDiagnostics.h).
    Q_PROPERTY(QObject* perfDiagnostics READ perfDiagnostics CONSTANT)

    // --- capture dialog ----------------------------------------------------
    // Device and format lists come from the source's own enumeration, so the UI
    // can only offer what the machine actually reports.
    Q_PROPERTY(QVariantList captureProfiles READ captureProfiles NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantList captureDevices READ captureDevices NOTIFY captureChanged)
    Q_PROPERTY(QString captureDeviceId READ captureDeviceId WRITE setCaptureDeviceId NOTIFY captureChanged)
    Q_PROPERTY(QString captureDeviceLabel READ captureDeviceLabel NOTIFY captureChanged)
    Q_PROPERTY(bool captureBlackmagicDevice READ captureBlackmagicDevice NOTIFY captureChanged)
    Q_PROPERTY(bool captureForceSdr READ captureForceSdr WRITE setCaptureForceSdr NOTIFY settingsChanged)
    Q_PROPERTY(bool amdNrGpu READ amdNrGpu CONSTANT)
    Q_PROPERTY(bool vfgAdaMediumLocked READ vfgAdaMediumLocked NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(bool isAdaGpu READ isAdaGpu NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(QVariantMap effectCapabilities READ effectCapabilities NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(QVariantList nrRuntimeChoices READ nrRuntimeChoices NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(QVariantList srBackendChoices READ srBackendChoices NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(bool captureFlipVertical READ captureFlipVertical WRITE setCaptureFlipVertical NOTIFY settingsChanged)
    // P4-e: the full capture connection, as the 1.4.4 panel: device details and
    // formats come from asynchronous DirectShow queries (never on the UI thread),
    // the choice is remembered in capture-preferences.v1 for "continue".
    Q_PROPERTY(QVariantList captureFormats READ captureFormats NOTIFY captureChanged)
    Q_PROPERTY(QString captureFormatKey READ captureFormatKey WRITE setCaptureFormatKey NOTIFY captureChanged)
    // The selected format's label ("" when none) and whether it gets the cost hint, so the
    // dialog never searches captureFormats itself (logs(18): 15474 formats hung it).
    Q_PROPERTY(QString captureFormatLabel READ captureFormatLabel NOTIFY captureChanged)
    Q_PROPERTY(bool captureFormatCostHint READ captureFormatCostHint NOTIFY captureChanged)
    Q_PROPERTY(bool captureMjpegSelected READ captureMjpegSelected NOTIFY captureChanged)
    // Resolution, frame rate and pixel format are three views of captureFormatKey.
    // Changing one retargets that key to a media type the device actually enumerated.
    Q_PROPERTY(QVariantList captureResolutionOptions READ captureResolutionOptions NOTIFY captureChanged)
    Q_PROPERTY(QString captureResolutionId READ captureResolutionId WRITE setCaptureResolutionId NOTIFY captureChanged)
    Q_PROPERTY(QVariantList captureFrameRateOptions READ captureFrameRateOptions NOTIFY captureChanged)
    // Rates the frame-rate menu leaves out unless preferences.captureShowAllFrameRates is on
    // (0: the card offers nothing beyond the common rates, so the switch is not shown).
    Q_PROPERTY(int captureHiddenFrameRates READ captureHiddenFrameRates NOTIFY captureChanged)
    Q_PROPERTY(QString captureFrameRateId READ captureFrameRateId WRITE setCaptureFrameRateId NOTIFY captureChanged)
    Q_PROPERTY(QVariantList capturePixelOptions READ capturePixelOptions NOTIFY captureChanged)
    Q_PROPERTY(QString capturePixelId READ capturePixelId WRITE setCapturePixelId NOTIFY captureChanged)
    Q_PROPERTY(QVariantList captureAudioInputs READ captureAudioInputs NOTIFY captureChanged)
    Q_PROPERTY(QString captureAudioInputStatus READ captureAudioInputStatus NOTIFY snapshotChanged)
    Q_PROPERTY(int captureAudioChoice READ captureAudioChoice WRITE setCaptureAudioChoice NOTIFY captureChanged)
    Q_PROPERTY(QVariantList captureAudioLayouts READ captureAudioLayouts NOTIFY captureChanged)
    Q_PROPERTY(int captureAudioChannels READ captureAudioChannels WRITE setCaptureAudioChannels NOTIFY captureChanged)
    Q_PROPERTY(bool captureVirtualAudioInstalled READ captureVirtualAudioInstalled NOTIFY captureChanged)
    Q_PROPERTY(bool captureVirtualAudioRemovalBlocked READ captureVirtualAudioRemovalBlocked NOTIFY mediaStateChanged)
    Q_PROPERTY(bool captureVirtualAudioBusy READ captureVirtualAudioBusy NOTIFY captureChanged)
    Q_PROPERTY(int captureColorSpace READ captureColorSpace WRITE setCaptureColorSpace NOTIFY captureChanged)
    Q_PROPERTY(int captureColorRange READ captureColorRange WRITE setCaptureColorRange NOTIFY captureChanged)
    // What the running source's transfer resolved to (vui / fallback / iptv-hlg /
    // manual), shown in the colour panel.
    Q_PROPERTY(QString fileColorSource READ fileColorSource NOTIFY snapshotChanged)
    // "HLG auto-detect". 0 = off, 1 = on, 2 = on with 8-bit compatibility. Read at open.
    Q_PROPERTY(int iptvHlgMode READ iptvHlgMode WRITE setIptvHlgMode NOTIFY captureChanged)
    Q_PROPERTY(double captureRequestedFps READ captureRequestedFps WRITE setCaptureRequestedFps NOTIFY captureChanged)
    Q_PROPERTY(int captureAudioIngress READ captureAudioIngress WRITE setCaptureAudioIngress NOTIFY settingsChanged)
    Q_PROPERTY(int captureBufferMode READ captureBufferMode WRITE setCaptureBufferMode NOTIFY settingsChanged)
    Q_PROPERTY(bool captureQueryBusy READ captureQueryBusy NOTIFY captureChanged)
    Q_PROPERTY(bool captureQueryTimedOut READ captureQueryTimedOut NOTIFY captureChanged)
    Q_PROPERTY(QString captureStatus READ captureStatus NOTIFY captureChanged)
    // Magewell Pro Capture low-latency mode (MagewellCapture.h): whether the selected device is
    // one, and a one-line state (active with its latency, missing runtime, or why it fell back).
    Q_PROPERTY(bool captureMagewellDevice READ captureMagewellDevice NOTIFY captureChanged)
    Q_PROPERTY(QString captureMagewellStatus READ captureMagewellStatus NOTIFY mediaStateChanged)

    // --- screen-capture dialog ---------------------------------------------
    Q_PROPERTY(QVariantList screenTargets READ screenTargets NOTIFY captureChanged)
    Q_PROPERTY(QString screenTargetId READ screenTargetId WRITE setScreenTargetId NOTIFY captureChanged)
    Q_PROPERTY(QString screenTargetLabel READ screenTargetLabel NOTIFY captureChanged)
    // Screen capture options (ScreenCaptureOptions): kind 0 window / 1 monitor,
    // method 0 WGC / 1 DXGI (monitor only), fps cap index into {follow,30,60,120,144,240},
    // pointer, crop margins in source pixels, and "fill the window".
    Q_PROPERTY(QVariantMap screenOptions READ screenOptions NOTIFY captureChanged)

    // Subtitles (P4-c): the engine's SubtitleLoader reads the embedded tracks and
    // the same-name external file; the old shell's SubtitleOverlay draws them as a
    // layered child of the native video window, so the picture's window region
    // also clips the subtitles away from QML popups. Style lives in preferences.
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY subtitlesChanged)
    Q_PROPERTY(int subtitlePrimary READ subtitlePrimary WRITE setSubtitlePrimary NOTIFY subtitlesChanged)
    Q_PROPERTY(int subtitleSecondary READ subtitleSecondary WRITE setSubtitleSecondary NOTIFY subtitlesChanged)
    Q_PROPERTY(int subtitleOffsetMs READ subtitleOffsetMs WRITE setSubtitleOffsetMs NOTIFY subtitlesChanged)
    Q_PROPERTY(QString subtitleStatus READ subtitleStatus NOTIFY subtitlesChanged)
    Q_PROPERTY(bool subtitleAligning READ subtitleAligning NOTIFY subtitlesChanged)
    // The text the overlay is drawing now (joined lines), for tests and the a11y name.
    Q_PROPERTY(QString subtitleText READ subtitleText NOTIFY subtitleTextChanged)
    // Extra space the shell keeps free at the bottom (fullscreen controls).
    Q_PROPERTY(int subtitleBottomInset READ subtitleBottomInset WRITE setSubtitleBottomInset NOTIFY subtitlesChanged)
    Q_PROPERTY(bool gameSubEnabled READ gameSubEnabled WRITE setGameSubEnabled NOTIFY gameSubChanged)
    Q_PROPERTY(QString gameSubStatus READ gameSubStatus NOTIFY gameSubChanged)
    Q_PROPERTY(QVariantMap gameSubCaption READ gameSubCaption NOTIFY gameSubChanged)
    Q_PROPERTY(QVariantMap gameSubMusic READ gameSubMusic NOTIFY gameSubChanged)
    Q_PROPERTY(QVariantMap gameSubPolice READ gameSubPolice NOTIFY gameSubChanged)
    Q_PROPERTY(QUrl gameSubHudSource READ gameSubHudSource NOTIFY gameSubChanged)
    Q_PROPERTY(int gameSubOffsetMs READ gameSubOffsetMs WRITE setGameSubOffsetMs NOTIFY preferencesChanged)
    Q_PROPERTY(int gameSubDisplayMode READ gameSubDisplayMode WRITE setGameSubDisplayMode NOTIFY preferencesChanged)
    Q_PROPERTY(int gameSubNpcMode READ gameSubNpcMode WRITE setGameSubNpcMode NOTIFY preferencesChanged)
    Q_PROPERTY(QString gameSubDatabaseName READ gameSubDatabaseName NOTIFY gameSubChanged)
    Q_PROPERTY(QString gameSubDirectory READ gameSubDirectory NOTIFY gameSubChanged)

    // --- ps5 dialog --------------------------------------------------------
    Q_PROPERTY(QString remotePlayHost READ remotePlayHost WRITE setRemotePlayHost NOTIFY settingsChanged)
    Q_PROPERTY(QString remotePlayPin READ remotePlayPin WRITE setRemotePlayPin NOTIFY settingsChanged)
    // P4-e PS5 Remote Play, ported from the 1.4.4 panel: saved pairings (shared
    // %LOCALAPPDATA%\Veyra\remoteplay, encrypted), discovery, pairing, Account ID lookup,
    // wake, stream profile, decode/sampling, view-only, login PIN, controller
    // forwarding and gyro calibration. `ps5` carries the form state.
    Q_PROPERTY(QVariantMap ps5 READ ps5 NOTIFY ps5Changed)
    // Physical pad -> console buttons, shared by PS5, Xbox and Moonlight. Index
    // matches SDL_GamepadButton. 0 means the physical button is not forwarded.
    Q_PROPERTY(QVariantList gamepadButtonMap READ gamepadButtonMap NOTIFY gamepadButtonMapChanged)
    Q_PROPERTY(QVariantMap ps5LoginPrompt READ ps5LoginPrompt NOTIFY ps5LoginPromptChanged)
    Q_PROPERTY(bool ps5VideoActive READ ps5VideoActive NOTIFY mediaStateChanged)
    Q_PROPERTY(QVariantList ps5Profiles READ ps5Profiles NOTIFY ps5Changed)
    Q_PROPERTY(QObject* psn READ psnModel NOTIFY psnChanged)
    // PS5 手柄控制 (采集卡对话框): a controller-only Remote Play session beside the
    // capture card, using the pairing selected in the PS5 dialog. {available,
    // enabled, background, state: off|starting|connected|pin|recovering|failed|
    // nopair, message, keepaliveFps (-1 = not yet), pad, gyro, touch}
    Q_PROPERTY(QVariantMap ps5Control READ ps5Control NOTIFY ps5ControlChanged)
    Q_PROPERTY(QVariantMap ps5GyroAim READ ps5GyroAim NOTIFY ps5GyroAimChanged)
    // PC streaming (Moonlight / Sunshine): hosts, pairing, apps and stream settings live in
    // `moonlight` (null when the build has no Moonlight); capture state and the stats overlay here.
    Q_PROPERTY(QObject* moonlight READ moonlightModel CONSTANT)
    // Xbox home streaming (unofficial): sign-in, consoles and stream state; null without Xbox support.
    Q_PROPERTY(QObject* xbox READ xboxModel CONSTANT)
    Q_PROPERTY(QVariantMap xboxControl READ xboxControl NOTIFY xboxControlChanged)
    Q_PROPERTY(bool xboxControlV2 READ xboxControlV2 NOTIFY xboxControlChanged)
    Q_PROPERTY(bool moonlightCaptured READ moonlightCaptured NOTIFY moonlightUiChanged)
    Q_PROPERTY(QObject* ps5Input READ ps5Input CONSTANT)
    Q_PROPERTY(bool moonlightStatsVisible READ moonlightStatsVisible WRITE setMoonlightStatsVisible NOTIFY moonlightUiChanged)

    // Shell preferences that are not enhancement settings: screenshot folder,
    // subtitle look, audio output. Stored in <data>/qml-preferences.v1.json and
    // validated key by key in setPreference(); anything unknown is refused.
    Q_PROPERTY(QVariantMap preferences READ preferences NOTIFY preferencesChanged)
    Q_PROPERTY(bool launchAtLogin READ launchAtLogin NOTIFY launchAtLoginChanged)
    Q_PROPERTY(QString gpuPriorityMode READ gpuPriorityMode NOTIFY preferencesChanged)
    Q_PROPERTY(QString gpuPriorityStatus READ gpuPriorityStatus NOTIFY preferencesChanged)
    Q_PROPERTY(QString nvidiaPowerProfileMode READ nvidiaPowerProfileMode NOTIFY preferencesChanged)
    Q_PROPERTY(bool nvidiaDrsRestartPending READ nvidiaDrsRestartPending NOTIFY nvidiaDrsRestartPendingChanged)
    Q_PROPERTY(bool enhancementPrewarmAvailable READ enhancementPrewarmAvailable CONSTANT)
    // The interface language in use after "auto" is resolved;
    // preferences.language holds the choice itself.
    Q_PROPERTY(QString uiLanguage READ uiLanguage NOTIFY preferencesChanged)
    Q_PROPERTY(QString screenshotDirectory READ screenshotDirectory NOTIFY preferencesChanged)
    Q_PROPERTY(QString hdrScreenshotMode READ hdrScreenshotMode NOTIFY preferencesChanged)
    Q_PROPERTY(QString lastScreenshot READ lastScreenshot NOTIFY preferencesChanged)
    // Live recording of the processed picture: the engine owns the encoder and
    // the file, the interface shows the state and starts or stops it.
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(bool localCaptureControlAvailable READ localCaptureControlAvailable NOTIFY localCaptureControlChanged)
    Q_PROPERTY(bool localCaptureControlEnabled READ localCaptureControlEnabled NOTIFY localCaptureControlChanged)
    Q_PROPERTY(bool virtualCameraEnabled READ virtualCameraEnabled NOTIFY virtualCameraChanged)
    Q_PROPERTY(QVariantMap virtualCameraState READ virtualCameraState NOTIFY virtualCameraChanged)
    Q_PROPERTY(int virtualCameraFps READ virtualCameraFps NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantMap recordingState READ recordingState NOTIFY recordingChanged)
    Q_PROPERTY(QString recordingDirectory READ recordingDirectory NOTIFY preferencesChanged)
    Q_PROPERTY(int recordingBitrateMbps READ recordingBitrateMbps NOTIFY preferencesChanged)
    Q_PROPERTY(int recordingFpsLimit READ recordingFpsLimit NOTIFY preferencesChanged)
    Q_PROPERTY(bool recordingHevc READ recordingHevc NOTIFY preferencesChanged)
    Q_PROPERTY(bool recordingAudio READ recordingAudio NOTIFY preferencesChanged)
    // Microphone (#101): mixed into the recorded sound, or on a track of its own.
    Q_PROPERTY(bool recordingMicrophone READ recordingMicrophone NOTIFY preferencesChanged)
    Q_PROPERTY(QString recordingMicrophoneId READ recordingMicrophoneId NOTIFY preferencesChanged)
    Q_PROPERTY(bool recordingMicrophoneTrack READ recordingMicrophoneTrack NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantList microphoneDevices READ microphoneDevices NOTIFY microphoneDevicesChanged)
    // Instant replay (#103): while enabled, the last replaySeconds of the
    // presented picture and sound stay in memory; saveReplay() writes them
    // next to the recordings.
    Q_PROPERTY(bool replayEnabled READ replayEnabled NOTIFY preferencesChanged)
    Q_PROPERTY(int replaySeconds READ replaySeconds NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantMap replayState READ replayState NOTIFY replayChanged)
    Q_PROPERTY(QString dataDirectory READ dataDirectory CONSTANT)
    // Rebindable shortcuts: action -> key sequence text (defaults merged in).
    Q_PROPERTY(QVariantMap shortcuts READ shortcuts NOTIFY preferencesChanged)
    // A text field in any Veyra window has keyboard focus: hotkeys stand aside.
    Q_PROPERTY(bool textInputFocused READ textInputFocused NOTIFY textInputFocusChanged)
    // The interface scale chosen for the next start (0 = follow Windows).
    Q_PROPERTY(int uiScaleActive READ uiScaleActive CONSTANT)
    Q_PROPERTY(bool obsGameCaptureActive READ obsGameCaptureActive CONSTANT)
    // G2a (deep-perf 2026-11-30): SR target follows the monitor (an option; default off).
    Q_PROPERTY(bool srTargetFollowDisplay READ srTargetFollowDisplay WRITE setSrTargetFollowDisplay NOTIFY settingsChanged)
    // O1: 直播 / OBS 兼容 in effect now (on, or auto with OBS running).
    Q_PROPERTY(bool obsCompatActive READ obsCompatActive NOTIFY preferencesChanged)
    // This run draws the interface in software because RivaTuner (RTSS) was running at start
    // (设置 → 监控软件兼容, main.cpp): its OSD then sits on the video only.
    Q_PROPERTY(bool overlayCompatActive READ overlayCompatActive CONSTANT)
    // This run draws the interface in software: 设置 → 界面绘制 (software unless GPU is
    // chosen) or one of the compatibility rules above (veyra/ui/InterfaceRenderer.h).
    Q_PROPERTY(bool softwareUiActive READ softwareUiActive CONSTANT)
    // Audio output (P4-d): the active WASAPI render endpoints by device id, the
    // stored choice (preferences.audioDevice, empty = system default) and what
    // the renderer actually opened, including a fallback to the default.
    Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY audioDevicesChanged)
    // The GPU the "GPU 占用" orb measures (设置 → 通用与外观): [{id, label}], the first
    // entry ("", 自动) picks the high-performance (discrete) GPU. Field report
    // 2026-10-02: the orb used to add the integrated and the discrete GPU together.
    Q_PROPERTY(QVariantList gpuMonitorChoices READ gpuMonitorChoices NOTIFY preferencesChanged)
    Q_PROPERTY(QString gpuMonitorName READ gpuMonitorName NOTIFY preferencesChanged)
    // 设置 -> "同时用这块显卡运算" (preference computeOnMonitorGpu): the GPU picked
    // for monitoring also runs enhancement, frame generation and export.
    Q_PROPERTY(QString computeGpuHint READ computeGpuHint NOTIFY preferencesChanged)
    Q_PROPERTY(QString audioOutputStatus READ audioOutputStatus NOTIFY audioDevicesChanged)
    Q_PROPERTY(bool audioOutputFallback READ audioOutputFallback NOTIFY audioDevicesChanged)
    Q_PROPERTY(QString logFile READ logFile CONSTANT)

    Q_PROPERTY(QString appName READ appName CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)

    // --- playback ----------------------------------------------------------
    Q_PROPERTY(bool deinterlaceAvailable READ deinterlaceAvailable CONSTANT)
    Q_PROPERTY(QString statusText READ statusText NOTIFY mediaStateChanged)
    Q_PROPERTY(bool timelineSeekable READ timelineSeekable NOTIFY mediaStateChanged)
    Q_PROPERTY(QVariantMap liveTimeshift READ liveTimeshift NOTIFY mediaStateChanged)
    Q_PROPERTY(bool openingSource READ openingSource NOTIFY mediaStateChanged)
    Q_PROPERTY(bool captureEnhancementLoading READ captureEnhancementLoading NOTIFY mediaStateChanged)
    // RX 7000 NR is still starting in the background (deferred file/stream start).
    Q_PROPERTY(bool nrPreparing READ nrPreparing NOTIFY mediaStateChanged)
    Q_PROPERTY(bool running READ running NOTIFY mediaStateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY mediaStateChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY mediaStateChanged)
    Q_PROPERTY(bool isImage READ isImage NOTIFY mediaStateChanged)
    Q_PROPERTY(bool isCapture READ isCapture NOTIFY mediaStateChanged)
    Q_PROPERTY(bool hasSource READ hasSource NOTIFY mediaStateChanged)
    Q_PROPERTY(double position READ position NOTIFY playbackTickChanged)
    Q_PROPERTY(double duration READ duration NOTIFY mediaStateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY playbackTickChanged)
    Q_PROPERTY(QString positionText READ positionText NOTIFY playbackTickChanged)
    Q_PROPERTY(QString durationText READ durationText NOTIFY mediaStateChanged)

    // --- source ------------------------------------------------------------
    Q_PROPERTY(int thumbnailGeneration READ thumbnailGeneration NOTIFY thumbnailGenerationChanged)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY mediaStateChanged)
    Q_PROPERTY(QString sourceSummary READ sourceSummary NOTIFY mediaStateChanged)
    Q_PROPERTY(int sourceWidth READ sourceWidth NOTIFY mediaStateChanged)
    Q_PROPERTY(int sourceHeight READ sourceHeight NOTIFY mediaStateChanged)
    Q_PROPERTY(double sourceFps READ sourceFps NOTIFY mediaStateChanged)
    Q_PROPERTY(int sourceRotation READ sourceRotation NOTIFY mediaStateChanged)
    Q_PROPERTY(int previewRotation READ previewRotation NOTIFY compareChanged)
    // The film's display aspect, so the window can snap to it in cinema mode
    // exactly as the prototype's fitAspect() does. 0 when nothing is open.
    Q_PROPERTY(double sourceAspect READ sourceAspect NOTIFY mediaStateChanged)
    Q_PROPERTY(double previewAspect READ previewAspect NOTIFY compareChanged)

    // --- live performance --------------------------------------------------
    // Submit FPS (Present calls) plus true scanout FPS & true scanout 1% low
    // (DXGI frame statistics). Scanout metrics never fall back to submit rates.
    Q_PROPERTY(double submitFps READ submitFps NOTIFY telemetryChanged)
    Q_PROPERTY(bool submitFpsKnown READ submitFpsKnown NOTIFY telemetryChanged)
    // 1% low of the presents over the last ten seconds (FramePaceWindow).
    Q_PROPERTY(double submitLowFps READ submitLowFps NOTIFY telemetryChanged)
    Q_PROPERTY(bool submitLowFpsKnown READ submitLowFpsKnown NOTIFY telemetryChanged)
    Q_PROPERTY(bool scanoutStatsActive READ scanoutStatsActive NOTIFY telemetryChanged)
    Q_PROPERTY(double scanoutFps READ scanoutFps NOTIFY telemetryChanged)
    Q_PROPERTY(bool scanoutFpsKnown READ scanoutFpsKnown NOTIFY telemetryChanged)
    Q_PROPERTY(double scanoutLowFps READ scanoutLowFps NOTIFY telemetryChanged)
    Q_PROPERTY(bool scanoutLowFpsKnown READ scanoutLowFpsKnown NOTIFY telemetryChanged)
    Q_PROPERTY(bool scanoutComposed READ scanoutComposed NOTIFY telemetryChanged)
    Q_PROPERTY(double scanoutDrops READ scanoutDrops NOTIFY telemetryChanged)
    Q_PROPERTY(double scanoutRepeats READ scanoutRepeats NOTIFY telemetryChanged)
    Q_PROPERTY(QString scanoutFpsHint READ scanoutFpsHint NOTIFY telemetryChanged)
    Q_PROPERTY(QString scanoutLowFpsHint READ scanoutLowFpsHint NOTIFY telemetryChanged)
    Q_PROPERTY(double lateMs READ lateMs NOTIFY telemetryChanged)
    Q_PROPERTY(double lateP95Ms READ lateP95Ms NOTIFY telemetryChanged)
    Q_PROPERTY(QString metricsSummary READ metricsSummary NOTIFY telemetryChanged)
    Q_PROPERTY(bool nrActive READ nrActive NOTIFY mediaStateChanged)
    Q_PROPERTY(bool nrAutoActive READ nrAutoActive NOTIFY mediaStateChanged)
    Q_PROPERTY(int nrAutoPercent READ nrAutoPercent NOTIFY mediaStateChanged)
    Q_PROPERTY(QString nrAutoStatus READ nrAutoStatus NOTIFY mediaStateChanged)
    Q_PROPERTY(bool srActive READ srActive NOTIFY mediaStateChanged)
    Q_PROPERTY(bool fgActive READ fgActive NOTIFY mediaStateChanged)
    Q_PROPERTY(bool captureRecovering READ captureRecovering NOTIFY mediaStateChanged)
    Q_PROPERTY(double captureFps READ captureFps NOTIFY telemetryChanged)
    Q_PROPERTY(double captureDropped READ captureDropped NOTIFY telemetryChanged)
    Q_PROPERTY(QString backendWarning READ backendWarning NOTIFY mediaStateChanged)

    // --- settings (what the UI shows) --------------------------------------
    Q_PROPERTY(bool nrEnabled READ nrEnabled WRITE setNrEnabled NOTIFY settingsChanged)
    Q_PROPERTY(int selectedNrLayer READ selectedNrLayer WRITE setSelectedNrLayer NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList nrLayers READ nrLayers NOTIFY nrLayersChanged)
    Q_PROPERTY(int nrLabPreviewMode READ nrLabPreviewMode NOTIFY nrLabPreviewChanged)
    // List mode's NR master switch: true while any NR layer is on.
    Q_PROPERTY(bool nrAnyEnabled READ nrAnyEnabled NOTIFY nrLayersChanged)
    Q_PROPERTY(bool srEnabled READ srEnabled WRITE setSrEnabled NOTIFY settingsChanged)
    Q_PROPERTY(int fgMultiplier READ fgMultiplier WRITE setFgMultiplier NOTIFY settingsChanged)
    Q_PROPERTY(bool lowLatency READ lowLatency WRITE setLowLatency NOTIFY settingsChanged)
    Q_PROPERTY(bool nrTemporal READ nrTemporal WRITE setNrTemporal NOTIFY settingsChanged)
    Q_PROPERTY(double nrHoldStrength READ nrHoldStrength WRITE setNrHoldStrength NOTIFY settingsChanged)
    Q_PROPERTY(int nrReuseMode READ nrReuseMode WRITE setNrReuseMode NOTIFY settingsChanged)
    Q_PROPERTY(bool nrReuseActive READ nrReuseActive NOTIFY mediaStateChanged)
    Q_PROPERTY(QString nrReuseStatus READ nrReuseStatus NOTIFY mediaStateChanged)
    Q_PROPERTY(double nrHoldTolerance READ nrHoldTolerance WRITE setNrHoldTolerance NOTIFY settingsChanged)
    Q_PROPERTY(bool videoHdr READ videoHdr WRITE setVideoHdr NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap videoHdrParams READ videoHdrParams NOTIFY videoHdrParamsChanged)
    // Spatial anti-aliasing (#53): the list card edits the first instance, created
    // on first use; node cards edit their own node by chain index.
    // Beauty nodes of the active chain in chain order (list mode: the group's layers).
    Q_PROPERTY(QVariantList beautyLayers READ beautyLayers NOTIFY beautyChanged)
    // The chain's shared face detection: quality, maxFaces, stability.
    Q_PROPERTY(QVariantMap beautyDetection READ beautyDetection NOTIFY beautyChanged)
    Q_PROPERTY(QString beautyStatus READ beautyStatus NOTIFY mediaStateChanged)
    Q_PROPERTY(bool beautyAnyEnabled READ beautyAnyEnabled NOTIFY beautyChanged)
    Q_PROPERTY(bool videoDenoiseEnabled READ videoDenoiseEnabled WRITE setVideoDenoiseEnabled NOTIFY videoDenoiseChanged)
    Q_PROPERTY(QVariantMap videoDenoiseParams READ videoDenoiseParams NOTIFY videoDenoiseChanged)
    Q_PROPERTY(bool antiAliasEnabled READ antiAliasEnabled WRITE setAntiAliasEnabled NOTIFY antiAliasChanged)
    Q_PROPERTY(QVariantMap antiAliasParams READ antiAliasParams NOTIFY antiAliasChanged)
    // Custom: static HDR output tuning (globals, every field live).
    Q_PROPERTY(bool hdrCurve READ hdrCurve WRITE setHdrCurve NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap hdrCurveParams READ hdrCurveParams NOTIFY settingsChanged)
    Q_PROPERTY(bool hdrMetadataEnabled READ hdrMetadataEnabled WRITE setHdrMetadataEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap hdrMetadataParams READ hdrMetadataParams NOTIFY settingsChanged)
    // One-click tuning presets (see hdrTuningPresets); "custom" when the sliders
    // no longer match any of them.
    Q_PROPERTY(QString hdrTuningPreset READ hdrTuningPreset NOTIFY settingsChanged)
    // One dial for the whole curve (0..200%, 100 = the preset as written) and the
    // display's own peak brightness (0 = ask the system). Both live next to the
    // baseline, so moving them never leaves the selected preset.
    Q_PROPERTY(int hdrCurveStrength READ hdrCurveStrength WRITE setHdrCurveStrength NOTIFY settingsChanged)
    Q_PROPERTY(int hdrDisplayPeakNits READ hdrDisplayPeakNits WRITE setHdrDisplayPeakNits NOTIFY settingsChanged)
    // What the system reports about the display, for the peak field's reset button.
    Q_PROPERTY(QVariantMap hdrDisplayInfo READ hdrDisplayInfo NOTIFY mediaStateChanged)
    // Custom: the source's own HDR numbers (container metadata), the one-click
    // recommendation derived from them, and the warning that compares the film's
    // peak with what the curve will actually cap.
    Q_PROPERTY(QVariantMap hdrSourceInfo READ hdrSourceInfo NOTIFY mediaStateChanged)
    Q_PROPERTY(QVariantMap hdrRecommendation READ hdrRecommendation NOTIFY mediaStateChanged)
    // Custom: whether the running source is SDR. Used only to word the recommendation
    // row (an SDR source has no HDR metadata, so "no metadata" would be misleading).
    Q_PROPERTY(bool sourceIsSdr READ sourceIsSdr NOTIFY mediaStateChanged)
    Q_PROPERTY(QVariantMap hdrPeakWarning READ hdrPeakWarning NOTIFY mediaStateChanged)
    // Custom: one remembered curve per display device, so moving the window to the
    // projector or the TV applies the settings tuned on that device.
    Q_PROPERTY(int hdrDisplayProfileCount READ hdrDisplayProfileCount NOTIFY preferencesChanged)
    // Custom: which preset system the panel shows. "legacy" is the original seven
    // presets, "axes" is content x environment. A UI choice kept in preferences:
    // both modes write the very same curve, so the saved session is unaffected.
    Q_PROPERTY(QString hdrPresetMode READ hdrPresetMode WRITE setHdrPresetMode NOTIFY preferencesChanged)

    // Which preset system established the curve in force. Kept apart from hdrPresetMode
    // on purpose: switching the panel view must not let the other system claim the curve,
    // so only an actual apply moves this.
    Q_PROPERTY(QString hdrAppliedFrom READ hdrAppliedFrom WRITE setHdrAppliedFrom NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantMap hdrAxes READ hdrAxes NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantMap hdrAxesMatch READ hdrAxesMatch NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap hdrDials READ hdrDials NOTIFY settingsChanged)
    // Custom: the curve sampled by the same function the shader runs, for the panel
    // graph (see hdrCurveLuminance).
    Q_PROPERTY(QVariantMap hdrCurveGraph READ hdrCurveGraph NOTIFY settingsChanged)
    // Custom: the live coverage measured by the presenter's probe (see the panel's
    // live meter). Invalid until a probe has completed.
    Q_PROPERTY(QVariantMap hdrCurveCoverage READ hdrCurveCoverage NOTIFY telemetryChanged)
    Q_PROPERTY(bool hdrTitleMemory READ hdrTitleMemory WRITE setHdrTitleMemory NOTIFY preferencesChanged)
    Q_PROPERTY(bool hdrAutoRecommend READ hdrAutoRecommend WRITE setHdrAutoRecommend NOTIFY preferencesChanged)
    Q_PROPERTY(int hdrTitleCount READ hdrTitleCount NOTIFY preferencesChanged)
    Q_PROPERTY(int nrStyle READ nrStyle WRITE setNrStyle NOTIFY settingsChanged)
    Q_PROPERTY(double nrIntensity READ nrIntensity WRITE setNrIntensity NOTIFY settingsChanged)
    Q_PROPERTY(double nrTone READ nrTone WRITE setNrTone NOTIFY settingsChanged)
    Q_PROPERTY(double nrStructure READ nrStructure WRITE setNrStructure NOTIFY settingsChanged)
    Q_PROPERTY(double nrSkin READ nrSkin WRITE setNrSkin NOTIFY settingsChanged)
    Q_PROPERTY(bool nrAutoMask READ nrAutoMask WRITE setNrAutoMask NOTIFY settingsChanged)
    Q_PROPERTY(bool nrUiCorrection READ nrUiCorrection WRITE setNrUiCorrection NOTIFY settingsChanged)
    Q_PROPERTY(int videoSrQuality READ videoSrQuality WRITE setVideoSrQuality NOTIFY settingsChanged)
    Q_PROPERTY(int dlssSrModel READ dlssSrModel WRITE setDlssSrModel NOTIFY settingsChanged)
    Q_PROPERTY(int fsrSrSharpness READ fsrSrSharpness WRITE setFsrSrSharpness NOTIFY settingsChanged)
    Q_PROPERTY(int fsrSrVersion READ fsrSrVersion WRITE setFsrSrVersion NOTIFY settingsChanged)
    Q_PROPERTY(QString fsrSrProviderText READ fsrSrProviderText NOTIFY mediaStateChanged)
    Q_PROPERTY(int vsrStrength READ vsrStrength WRITE setVsrStrength NOTIFY settingsChanged)
    Q_PROPERTY(int nisSharpness READ nisSharpness WRITE setNisSharpness NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList dlssSrModelChoices READ dlssSrModelChoices CONSTANT)
    // Three-step SR (RTX Video SR). srPrescale: 0 off, 1..4 720p/900p/1080p/1440p,
    // 150..190 a manual 50..90 %. srOutput: 0 keep the SR result, 1 source size, 2..6 2K/4K/5K/6K/7K.
    Q_PROPERTY(int srPrescale READ srPrescale WRITE setSrPrescale NOTIFY settingsChanged)
    Q_PROPERTY(bool dualSrEnabled READ dualSrEnabled WRITE setDualSrEnabled NOTIFY settingsChanged)
    Q_PROPERTY(int dualSrTargetIndex READ dualSrTargetIndex WRITE setDualSrTargetIndex NOTIFY settingsChanged)
    Q_PROPERTY(int dualSrQuality READ dualSrQuality WRITE setDualSrQuality NOTIFY settingsChanged)
    Q_PROPERTY(int srOutput READ srOutput WRITE setSrOutput NOTIFY settingsChanged)
    // Smart SR (EnhancementSettings::smartSr): render detection for one standard RTX Video SR pass.
    Q_PROPERTY(bool smartSr READ smartSr WRITE setSmartSr NOTIFY settingsChanged)
    // The highest render height it takes: 1080, 1440, 1760 or 0 (any).
    Q_PROPERTY(int smartSrLimit READ smartSrLimit WRITE setSmartSrLimit NOTIFY settingsChanged)
    // What it takes a video file for: 0 estimates, 1 leaves files alone, a height is the real
    // resolution of the file that is open and is remembered for it.
    Q_PROPERTY(int smartSrFile READ smartSrFile WRITE setSmartSrFile NOTIFY settingsChanged)
    // The heights that can be stated for the file that is open, all of them without one.
    Q_PROPERTY(QVariantList smartSrFileHeights READ smartSrFileHeights NOTIFY mediaStateChanged)
    Q_PROPERTY(bool protectionEnabled READ protectionEnabled WRITE setProtectionEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap protectionState READ protectionState NOTIFY protectionChanged)
    Q_PROPERTY(bool exclusionOverlayVisible READ exclusionOverlayVisible WRITE setExclusionOverlayVisible NOTIFY protectionChanged)
    Q_PROPERTY(QVariantMap exclusionState READ exclusionState NOTIFY protectionChanged)
    Q_PROPERTY(QVariantMap nrStabilizerState READ nrStabilizerState NOTIFY nrStabilizerChanged)
    Q_PROPERTY(bool colorEnabled READ colorEnabled WRITE setColorEnabled NOTIFY settingsChanged)
    Q_PROPERTY(int audioOffsetMs READ audioOffsetMs WRITE setAudioOffsetMs NOTIFY settingsChanged)
    // 1.4.4 声音补偿: 0 自动(软件估算) / 1 手动 / 2 关闭; live sources only.
    Q_PROPERTY(int audioSyncMode READ audioSyncMode WRITE setAudioSyncMode NOTIFY settingsChanged)
    Q_PROPERTY(bool audioSyncLive READ audioSyncLive NOTIFY mediaStateChanged)
    Q_PROPERTY(double audioCompensationMs READ audioCompensationMs NOTIFY telemetryChanged)
    // Performance orbs and the status light (1.4.4 live status dashboard).
    Q_PROPERTY(double gpuUtilization READ gpuUtilization NOTIFY perfChanged)
    Q_PROPERTY(bool gpuUtilizationKnown READ gpuUtilizationKnown NOTIFY perfChanged)
    Q_PROPERTY(QString runStatus READ runStatus NOTIFY perfChanged)
    Q_PROPERTY(QString runStatusLevel READ runStatusLevel NOTIFY perfChanged)
    Q_PROPERTY(QString runStatusDetail READ runStatusDetail NOTIFY perfChanged)
    Q_PROPERTY(QString runStatusAction READ runStatusAction NOTIFY perfChanged)
    Q_PROPERTY(QString runStatusHint READ runStatusHint NOTIFY perfChanged)
    // Live FG output hint ("当前帧率…超出屏幕刷新率，建议降至…"), empty when the
    // output fits; a suggestion only, the multiplier is never changed.
    Q_PROPERTY(QString fgDisplayHint READ fgDisplayHint NOTIFY perfChanged)
    // Effective FG tier/multiplier when auto step-down or VFG auto-regulate is active.
    Q_PROPERTY(QString fgEffectiveBadge READ fgEffectiveBadge NOTIFY perfChanged)
    Q_PROPERTY(QString fgEffectiveDetail READ fgEffectiveDetail NOTIFY perfChanged)
    // --- online streaming (Bilibili / YouTube / Twitch direct playback) -----
    Q_PROPERTY(QVariantMap onlineStreamState READ onlineStreamState NOTIFY onlineStreamChanged)
    Q_PROPERTY(QVariantMap bilibiliAuth READ bilibiliAuth NOTIFY onlineAuthChanged)
    Q_PROPERTY(QVariantMap onlineResolverTools READ onlineResolverTools NOTIFY onlineToolsChanged)
    Q_PROPERTY(bool danmakuEnabled READ danmakuEnabled WRITE setDanmakuEnabled NOTIFY preferencesChanged)
    Q_PROPERTY(bool fgOverBudget READ fgOverBudget NOTIFY perfChanged)
    Q_PROPERTY(QString fgDowngradeLabel READ fgDowngradeLabel NOTIFY perfChanged)
    Q_PROPERTY(QVariantList scenarioPresets READ scenarioPresets NOTIFY effectCapabilitiesChanged)
    Q_PROPERTY(QStringList runOptions READ runOptions NOTIFY perfChanged)
    Q_PROPERTY(double effectiveOutputFps READ effectiveOutputFps NOTIFY perfChanged)
    // Achieved output rate / effective policy target; -1 while unknown.
    Q_PROPERTY(double outputRateRatio READ outputRateRatio NOTIFY perfChanged)
    // Frame interval history (ms, newest last) for the frame-time line.
    Q_PROPERTY(QVariantList frameTimes READ frameTimes NOTIFY perfChanged)
    // 补帧 / 光流 (design gap A1-A5): motion estimation quality 0 性能 1 平衡 2 质量,
    // AMD half-resolution flow, content cadence (engine::ContentRate order).
    Q_PROPERTY(int flowQuality READ flowQuality WRITE setFlowQuality NOTIFY settingsChanged)
    Q_PROPERTY(bool amdFlowHalf READ amdFlowHalf WRITE setAmdFlowHalf NOTIFY settingsChanged)
    // 建筑/周期纹理稳流: phase-correlation pyramid + affine planes for AMD FidelityFX flow (Issue #391).
    Q_PROPERTY(bool amdFlowPyramid READ amdFlowPyramid WRITE setAmdFlowPyramid NOTIFY settingsChanged)
    Q_PROPERTY(bool amdFlowObject READ amdFlowObject WRITE setAmdFlowObject NOTIFY settingsChanged)
    Q_PROPERTY(bool amdFlowObjectForcesMotion READ amdFlowObjectForcesMotion NOTIFY settingsChanged)
    // 边缘神盾: refined optical-flow motion for XeSS (EnhancementSettings::fgMotionRefine).
    Q_PROPERTY(bool edgeAegis READ edgeAegis WRITE setEdgeAegis NOTIFY settingsChanged)
    // 画面边缘修补: post-FG border splat repair (EnhancementSettings::fgBorderGuard).
    Q_PROPERTY(bool edgeRepair READ edgeRepair WRITE setEdgeRepair NOTIFY settingsChanged)
    // 补帧防闪烁: post-FG detail anti-flicker (EnhancementSettings::fgAntiFlicker).
    Q_PROPERTY(bool fgAntiFlicker READ fgAntiFlicker WRITE setFgAntiFlicker NOTIFY settingsChanged)
    // DLSS 性能模式: NVIDIA's DLSS-G performance mode (EnhancementSettings::dlssgLite);
    // available when the package carries its runtime (runtime/experimental/dlssg-lite).
    Q_PROPERTY(bool dlssgLite READ dlssgLite WRITE setDlssgLite NOTIFY settingsChanged)
    // VFG 自动调控: EnhancementSettings::vfgAutoRegulate.
    Q_PROPERTY(bool vfgAutoRegulate READ vfgAutoRegulate WRITE setVfgAutoRegulate NOTIFY settingsChanged)
    // 补帧丝滑: EnhancementSettings::fgSmooth.
    Q_PROPERTY(bool fgSmooth READ fgSmooth WRITE setFgSmooth NOTIFY settingsChanged)
    // 自适应倍率 / 帧节奏修复 / HUD 自动锁定 (ported from PushFPS): EnhancementSettings::
    // fgAdaptive, pacingRepair and hudLock, global controls kept in shell preferences.
    Q_PROPERTY(bool fgAdaptive READ fgAdaptive WRITE setFgAdaptive NOTIFY settingsChanged)
    Q_PROPERTY(bool pacingRepair READ pacingRepair WRITE setPacingRepair NOTIFY settingsChanged)
    Q_PROPERTY(bool hudAllEffects READ hudAllEffects WRITE setHudAllEffects NOTIFY settingsChanged)
    Q_PROPERTY(bool hudLock READ hudLock WRITE setHudLock NOTIFY settingsChanged)
    Q_PROPERTY(int hudProtect READ hudProtect WRITE setHudProtect NOTIFY settingsChanged)
    Q_PROPERTY(bool subtitleHold READ subtitleHold WRITE setSubtitleHold NOTIFY settingsChanged)
    Q_PROPERTY(bool dynamicHud READ dynamicHud WRITE setDynamicHud NOTIFY settingsChanged)
    Q_PROPERTY(bool dlssgLiteAvailable READ dlssgLiteAvailable CONSTANT)
    Q_PROPERTY(QString dlssgLiteHint READ dlssgLiteHint NOTIFY mediaStateChanged)
    Q_PROPERTY(int contentRate READ contentRate WRITE setContentRate NOTIFY settingsChanged)
    Q_PROPERTY(int hdrOutputMode READ hdrOutputMode WRITE setHdrOutputMode NOTIFY settingsChanged)
    Q_PROPERTY(int fgMotionSource READ fgMotionSource WRITE setFgMotionSource NOTIFY settingsChanged)
    Q_PROPERTY(int srMotionSource READ srMotionSource WRITE setSrMotionSource NOTIFY settingsChanged)
    Q_PROPERTY(int nrMotionSource READ nrMotionSource WRITE setNrMotionSource NOTIFY settingsChanged)
    Q_PROPERTY(bool nrUsesOpticalFlow READ nrUsesOpticalFlow NOTIFY settingsChanged)
    Q_PROPERTY(int nvidiaFlowGrid READ nvidiaFlowGrid WRITE setNvidiaFlowGrid NOTIFY settingsChanged)
    Q_PROPERTY(int activeNvidiaFlowGrid READ activeNvidiaFlowGrid NOTIFY snapshotChanged)
    // Presentation: display sync 0 允许撕裂 1 垂直同步 2 自动; output cap 0 关闭
    // 1 跟随显示器 2 自定义 (+ fps). Owned by XeSS when presentationOwned.
    Q_PROPERTY(int displaySync READ displaySync WRITE setDisplaySync NOTIFY presentationChanged)
    // 可变刷新 switch (persisted with the presentation settings) and the
    // presenting monitor's VRR level: 0 unknown, 1 the monitor cannot do VRR
    // (switch greyed), 2 it can but the driver setting is off, 3 possible,
    // 4 active; vrrHint explains it beside the switch.
    Q_PROPERTY(bool variableRefresh READ variableRefresh WRITE setVariableRefresh NOTIFY presentationChanged)
    // Explicit per-application driver setup, independent of the presentation switch.
    Q_PROPERTY(QObject* nvidiaVrrProfile READ nvidiaVrrProfile CONSTANT)
    Q_PROPERTY(QObject* liveTranslation READ liveTranslation CONSTANT)
    Q_PROPERTY(int vrrState READ vrrState NOTIFY perfChanged)
    Q_PROPERTY(QString vrrHint READ vrrHint NOTIFY perfChanged)
    // Display state of the shown monitor for the 信号 card: Windows HDR (-1
    // unknown, 0 off, 1 on), refresh rate (0 unknown) and a short VRR summary.
    // Everything is read on events only (startup, another monitor, a display
    // change, the switch turned on); 刷新显示器状态 (recheckDisplay) asks the
    // driver again, and displayChecking is true until that answer arrives.
    Q_PROPERTY(int displayHdr READ displayHdr NOTIFY perfChanged)
    Q_PROPERTY(double displayRefreshHz READ displayRefreshHz NOTIFY perfChanged)
    Q_PROPERTY(QString vrrSummary READ vrrSummary NOTIFY perfChanged)
    Q_PROPERTY(bool displayChecking READ displayChecking NOTIFY perfChanged)
    Q_PROPERTY(int outputRateMode READ outputRateMode WRITE setOutputRateMode NOTIFY presentationChanged)
    Q_PROPERTY(double outputCustomFps READ outputCustomFps WRITE setOutputCustomFps NOTIFY presentationChanged)
    Q_PROPERTY(bool presentationOwned READ presentationOwned NOTIFY mediaStateChanged)
    Q_PROPERTY(QString presentationStatus READ presentationStatus NOTIFY mediaStateChanged)
    // 显示: compare 0 增强 1 原画 2 分屏; base false 输入原画 / true 增强前底图;
    // split 0..1 of the picture. Aspect 0 适应 1 原始 2 填充.
    Q_PROPERTY(int compareMode READ compareMode WRITE setCompareMode NOTIFY compareChanged)
    Q_PROPERTY(bool compareBase READ compareBase WRITE setCompareBase NOTIFY compareChanged)
    Q_PROPERTY(double compareSplit READ compareSplit NOTIFY compareChanged)
    Q_PROPERTY(int aspectMode READ aspectMode WRITE setAspectMode NOTIFY compareChanged)
    Q_PROPERTY(double viewZoom READ viewZoom WRITE setViewZoom NOTIFY compareChanged)
    Q_PROPERTY(double viewPanX READ viewPanX WRITE setViewPanX NOTIFY compareChanged)
    Q_PROPERTY(double viewPanY READ viewPanY WRITE setViewPanY NOTIFY compareChanged)
    Q_PROPERTY(int adaptivePreservation READ adaptivePreservation WRITE setAdaptivePreservation NOTIFY compareChanged)
    Q_PROPERTY(int adaptiveZoom READ adaptiveZoom WRITE setAdaptiveZoom NOTIFY compareChanged)
    // Measured audio/video skew of a live source (ms); unknown otherwise.
    Q_PROPERTY(double audioSkewMs READ audioSkewMs NOTIFY telemetryChanged)
    Q_PROPERTY(bool audioSkewKnown READ audioSkewKnown NOTIFY telemetryChanged)
    // Export: an estimate of the output size ("" when there is nothing to base it on).
    Q_PROPERTY(QString exportSizeEstimate READ exportSizeEstimate NOTIFY exportChanged)
    // 继续上次: {kind: capture|ps5|screen, label, summary}; empty when none.
    Q_PROPERTY(QVariantMap lastSource READ lastSource NOTIFY preferencesChanged)
    // P5 (2026-09-29): what is playing, for the page headers.
    // sourceKind: "" | file | image | capture | ps5 | screen.
    Q_PROPERTY(QString sourceKind READ sourceKind NOTIFY mediaStateChanged)
    Q_PROPERTY(QString sourceTitle READ sourceTitle NOTIFY mediaStateChanged)
    // "1080p60 · YUY2 · SDR": reported values only.
    Q_PROPERTY(QString sourceFormatText READ sourceFormatText NOTIFY mediaStateChanged)
    Q_PROPERTY(QString sourceRateText READ sourceRateText NOTIFY mediaStateChanged)
    // 调色 undo / redo / copy / paste for the selected colour layer.
    Q_PROPERTY(bool colourCanUndo READ colourCanUndo NOTIFY settingsChanged)
    Q_PROPERTY(bool colourCanRedo READ colourCanRedo NOTIFY settingsChanged)
    Q_PROPERTY(bool colourCanPaste READ colourCanPaste NOTIFY settingsChanged)
    // Export queue rows: [{name, input, output, state, progress, note, current}].
    Q_PROPERTY(QVariantList exportItems READ exportItems NOTIFY exportChanged)
    Q_PROPERTY(QObject* exportQueueModel READ exportQueueModel CONSTANT)
    Q_PROPERTY(int exportContainer READ exportContainer WRITE setExportContainer NOTIFY exportChanged)
    Q_PROPERTY(int exportReadyCount READ exportReadyCount NOTIFY exportChanged)
    Q_PROPERTY(QVariantList exportTracks READ exportTracks NOTIFY exportChanged)
    Q_PROPERTY(int exportAudioPolicy READ exportAudioPolicy NOTIFY exportChanged)
    Q_PROPERTY(int exportSubtitlePolicy READ exportSubtitlePolicy NOTIFY exportChanged)
    Q_PROPERTY(bool exportSelectionEditable READ exportSelectionEditable NOTIFY exportChanged)
    Q_PROPERTY(bool exportCompletionSound READ exportCompletionSound WRITE setExportCompletionSound NOTIFY exportChanged)
    // Capture dialog preview: the session's poster still (the engine's own
    // first-frame poster), as a data URL; "" when the session has none. Never a
    // periodic readback: that would stall the live capture path.
    Q_PROPERTY(QString capturePreviewUrl READ capturePreviewUrl NOTIFY mediaStateChanged)
    Q_PROPERTY(QString captureSignalText READ captureSignalText NOTIFY mediaStateChanged)
    Q_PROPERTY(QString captureSignalLevel READ captureSignalLevel NOTIFY mediaStateChanged)
    // A live source (PS5 / capture) that is still opening: what the picture area
    // says meanwhile ("" once it plays or when nothing is opening).
    Q_PROPERTY(QString liveOpeningText READ liveOpeningText NOTIFY mediaStateChanged)
    // Network / server playback (#48): the signal-panel line ("缓冲 18.2 s · 下载 12.4 MB/s · 重连 0"),
    // whether playback is paused to buffer, and the reason text shown while it is.
    Q_PROPERTY(bool networkActive READ networkActive NOTIFY mediaStateChanged)
    Q_PROPERTY(bool networkHolding READ networkHolding NOTIFY mediaStateChanged)
    Q_PROPERTY(QString networkSummary READ networkSummary NOTIFY telemetryChanged)
    Q_PROPERTY(QString networkNotice READ networkNotice NOTIFY telemetryChanged)
    // Protection regions as the engine holds them: [{left,top,right,bottom,ellipse}].
    Q_PROPERTY(QVariantList protectionRegions READ protectionRegions NOTIFY protectionChanged)
    Q_PROPERTY(QString protectionDrawShape READ protectionDrawShape NOTIFY protectionDrawChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY mediaStateChanged)
    Q_PROPERTY(double maximumVolume READ maximumVolume CONSTANT)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mediaStateChanged)
    Q_PROPERTY(double playbackSpeed READ playbackSpeed NOTIFY playbackTickChanged)
    Q_PROPERTY(double playbackRate READ playbackRate WRITE setPlaybackRate NOTIFY mediaStateChanged)
    Q_PROPERTY(double minimumPlaybackRate READ minimumPlaybackRate CONSTANT)
    Q_PROPERTY(double maximumPlaybackRate READ maximumPlaybackRate CONSTANT)
    // True while the engine has not yet applied what the UI asked for. The UI
    // shows the pending value and marks it, rather than lying about the state.
    Q_PROPERTY(bool applying READ applying NOTIFY mediaStateChanged)

    // --- effect chain ------------------------------------------------------
    // The chain as data. List mode renders it; node mode renders the same
    // objects with positions. Both edit one chain, so switching modes never
    // loses work.
    Q_PROPERTY(QVariantList chain READ chain NOTIFY chainChanged)
    Q_PROPERTY(QVariantList nodeConnections READ nodeConnections NOTIFY chainChanged)
    Q_PROPERTY(QVariantList effectCatalog READ effectCatalog NOTIFY chainChanged)
    Q_PROPERTY(QString chainError READ chainError NOTIFY chainChanged)
    Q_PROPERTY(bool chainValid READ chainValid NOTIFY chainChanged)
    Q_PROPERTY(int nodeMode READ nodeMode WRITE setNodeMode NOTIFY chainChanged)

    // --- dialogs the UI opens ----------------------------------------------
    Q_PROPERTY(QVariantList recentFiles READ recentFiles NOTIFY recentFilesChanged)
    Q_PROPERTY(QObject* playlist READ playlist CONSTANT)
    Q_PROPERTY(bool m3uBusy READ m3uBusy NOTIFY m3uStateChanged)
    Q_PROPERTY(QVariantList presets READ presets NOTIFY presetsChanged)
    // The name of the preset currently in effect, or "自定义" when the
    // settings no longer match any stored preset. Derived, never guessed.
    Q_PROPERTY(QString currentPresetName READ currentPresetName NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY mediaStateChanged)
    Q_PROPERTY(int selectedAudioTrack READ selectedAudioTrack WRITE setSelectedAudioTrack NOTIFY mediaStateChanged)
    // The last capture session the user actually ran, for the home page's
    // "continue" row. Absent until one exists: nothing is invented.
    Q_PROPERTY(bool hasCaptureSession READ hasCaptureSession NOTIFY mediaStateChanged)
    Q_PROPERTY(QString captureSessionSummary READ captureSessionSummary NOTIFY mediaStateChanged)
    Q_PROPERTY(QString colorStatus READ colorStatus NOTIFY mediaStateChanged)
    Q_PROPERTY(QString videoHdrStatus READ videoHdrStatus NOTIFY mediaStateChanged)
    Q_PROPERTY(bool hdrOutputActive READ hdrOutputActive NOTIFY mediaStateChanged)

    // --- export ------------------------------------------------------------
    // Backed by the real ExportJobManager: state, progress and encoded counts come
    // from its snapshot, not from a counter this file keeps.
    Q_PROPERTY(bool exportRunning READ exportRunning NOTIFY exportChanged)
    Q_PROPERTY(bool exportPaused READ exportPaused NOTIFY exportChanged)
    Q_PROPERTY(double exportProgress READ exportProgress NOTIFY exportChanged)
    Q_PROPERTY(QString exportStatus READ exportStatus NOTIFY exportChanged)
    Q_PROPERTY(QString exportTarget READ exportTarget NOTIFY exportChanged)
    Q_PROPERTY(int exportEncoded READ exportEncoded NOTIFY exportChanged)
    Q_PROPERTY(int exportGenerated READ exportGenerated NOTIFY exportChanged)
    Q_PROPERTY(bool exportHevc READ exportHevc WRITE setExportHevc NOTIFY exportChanged)
    Q_PROPERTY(int exportBitrateMbps READ exportBitrateMbps WRITE setExportBitrateMbps NOTIFY exportChanged)
    Q_PROPERTY(int exportRateControl READ exportRateControl WRITE setExportRateControl NOTIFY exportChanged)
    Q_PROPERTY(double exportEtaSeconds READ exportEtaSeconds NOTIFY exportChanged)
    Q_PROPERTY(int exportQueueCount READ exportQueueCount NOTIFY exportChanged)
    // Queue items that could not start, and why the latest one failed.
    Q_PROPERTY(int exportQueueFailures READ exportQueueFailures NOTIFY exportChanged)
    Q_PROPERTY(QString exportQueueFailure READ exportQueueFailure NOTIFY exportChanged)
    // Image export (P4-b): each image goes through the real player chain (open,
    // first processed frame, the engine's own frame save), one after another.
    Q_PROPERTY(bool imageBatchActive READ imageBatchActive NOTIFY imageBatchChanged)
    Q_PROPERTY(int imageBatchDone READ imageBatchDone NOTIFY imageBatchChanged)
    Q_PROPERTY(int imageBatchTotal READ imageBatchTotal NOTIFY imageBatchChanged)
    Q_PROPERTY(int imageBatchFailures READ imageBatchFailures NOTIFY imageBatchChanged)
    Q_PROPERTY(QString imageBatchStatus READ imageBatchStatus NOTIFY imageBatchChanged)
    // The preset the export will use. The design requires export to select a
    // preset (list or node) rather than assembling effects separately.
    Q_PROPERTY(QString exportPresetName READ exportPresetName NOTIFY exportChanged)
    Q_PROPERTY(int exportSrTargetIndex READ exportSrTargetIndex WRITE setExportSrTargetIndex NOTIFY exportChanged)
    Q_PROPERTY(double exportTrimStart READ exportTrimStart WRITE setExportTrimStart NOTIFY exportChanged)
    Q_PROPERTY(double exportTrimEnd READ exportTrimEnd WRITE setExportTrimEnd NOTIFY exportChanged)
    // The super-resolution target, which is what actually decides the export size
    // in this engine (0 = source, then Qhd/Uhd4K/Uhd8K). A separate "export
    // resolution" field does not exist, so the UI exposes the real control instead
    // of a picker that would change nothing.
    Q_PROPERTY(int srTargetIndex READ srTargetIndex WRITE setSrTargetIndex NOTIFY settingsChanged)
    Q_PROPERTY(QString srTargetLabel READ srTargetLabel NOTIFY settingsChanged)
    // Presets as a picker model: one preset concept, list and node together.
    Q_PROPERTY(QVariantList presetChoices READ presetChoices NOTIFY presetsChanged)
    // The design's save flow lists what the preset will contain before naming it:
    // each part, its current summary, and whether it is being saved.
    Q_PROPERTY(QVariantList presetSaveParts READ presetSaveParts NOTIFY chainChanged)
    // Which preset the app opens with, as the manage page's "set default" uses.
    Q_PROPERTY(int defaultPresetIndex READ defaultPresetIndex NOTIFY presetsChanged)

    // --- colour page -------------------------------------------------------
    // The engine's ColorSettings carries a large parameter set. Rather than one
    // property per field, the page reads and writes them by name through one pair
    // of calls, and colourParameters() reports the catalogue the UI builds its
    // controls from - so a control can only exist for a parameter that is real.
    Q_PROPERTY(QVariantList colourParameters READ colourParameters NOTIFY colourParamsChanged)
    // The same catalogue grouped by section, so the page can nest its collapsible
    // sub-panels without re-grouping in QML.
    Q_PROPERTY(QVariantList colourGroups READ colourGroups NOTIFY colourParamsChanged)
    Q_PROPERTY(int selectedColourLayer READ selectedColourLayer WRITE setSelectedColourLayer NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap colourState READ colourState NOTIFY settingsChanged)
    // Imported .cube files (ColorLutStore, the folder the engine resolves) and
    // the saved colour looks (ColorLookStore): a colour preset is one Color
    // node's settings, separate from the whole-chain presets.
    Q_PROPERTY(QVariantList lutLibrary READ lutLibrary NOTIFY colourLibraryChanged)
    Q_PROPERTY(QVariantList colourLooks READ colourLooks NOTIFY colourLibraryChanged)

public:
    QObject* playlist() const;
    bool m3uBusy() const;
    Q_INVOKABLE void showPlaylist();
    Q_INVOKABLE bool playAdjacentTrack(int delta);
    Q_INVOKABLE void addPlaylistFilesDialog();
    Q_INVOKABLE void addPlaylistFolderDialog();
    Q_INVOKABLE void importM3uFileDialog();
    Q_INVOKABLE bool importM3uFile(const QString& path, bool autoPlayFirst = false);
    Q_INVOKABLE bool importM3uUrl(const QString& address, bool autoPlayFirst = false);
    Q_INVOKABLE bool refreshM3uSource(const QString& sourceId);
    Q_INVOKABLE bool removeM3uSource(const QString& sourceId);
    Q_INVOKABLE void openDroppedUrls(const QList<QUrl>& urls);
    bool amdNrGpu() const;
    QVariantMap effectCapabilities() const;
    QVariantList nrRuntimeChoices() const;
    QVariantList srBackendChoices() const;
    // RTX Video SR family / tier helpers for the SR lists (see Enhancement.cpp).
    Q_INVOKABLE QString srAlgorithmOf(int quality) const;
    Q_INVOKABLE int srTierOf(int quality) const;
    Q_INVOKABLE int srQualityFor(const QString& algorithm,int tier) const;
    Q_INVOKABLE QVariantList srTierChoices(int quality) const;
    Q_INVOKABLE QString srQualityLabel(int quality,bool withFamily) const;
    Q_INVOKABLE QVariantMap effectAvailability(const QString& id) const;
    // `engine` must outlive the bridge. `dataDirectory` holds ui-session.v1 and
    // the preset library; empty means the default user data directory.
    QmlPlayerBridge(engine::EngineController& engine, std::filesystem::path dataDirectory = {},
                    QObject* parent = nullptr);
    ~QmlPlayerBridge() override;

    QString outputSummary() const;
    QVariantMap inputSignal() const;
    QString previewSummary() const;
    QString srStageSummary() const;
    QString srStageNote() const;
    bool srUnscaled4kNotice() const;
    QString smartSrStatus() const;
    bool smartSrRunning() const;
    double queuedFrames() const;
    bool queuedFramesKnown() const;
    int skippedFrames() const;
    QString flowBackend() const;
    int opticalFlowChoice() const;
    Q_INVOKABLE bool setOpticalFlowChoice(int backend);
    QVariantList stageTimings() const;
    QVariantList cpuTimings() const;
    QVariantMap nodeTimings() const;
    QVariantMap nodeAnchors() const;
    Q_INVOKABLE bool setNodeAnchor(const QString& key, double x, double y);
    Q_INVOKABLE QVariantMap colourStateAt(int index) const;
    double stageBudgetMs() const;
    double chainTotalMs() const;
    bool chainTotalMsKnown() const;
    double scheduleP95Ms() const;

    QString fgBackendName() const;
    QVariantList fgBackendChoices() const;
    QString fgProviderText() const;
    void setFgBackendName(const QString& value);
    int vfgQuality() const;
    void setVfgQuality(int value);
    QVariantList vfgQualityChoices() const;
    bool vfgPerfOptimized() const;
    void setVfgPerfOptimized(bool value);
    bool vfgPerfOptimizedLocked() const;
    bool vfgPerfOptimizedAvailable() const;
    bool vfgPerfOptimizedActive() const;
    int vfgFlowResolution() const;
    void setVfgFlowResolution(int value);
    int vfgHighFlowResolution() const;
    void setVfgHighFlowResolution(int value);
    int fgMaxMultiplier() const;
    bool fgEnabled() const;
    void setFgEnabled(bool enabled);
    QVariantMap anrDownload() const;
    Q_INVOKABLE void downloadAnr();
    Q_INVOKABLE void cancelAnrDownload();
    QVariantMap rifeDownload() const;
    Q_INVOKABLE void downloadRife();
    Q_INVOKABLE void cancelRifeDownload();
    QString submitFpsLabel() const;
    bool captureHalfRateSuggested() const;
    QVariantList fgMultiplierChoices() const;
    bool fgStrict() const;
    void setFgStrict(bool value);
    bool fgLowQueue() const;
    int nvidiaLowLatency() const;
    void setNvidiaLowLatency(int value);
    bool nvidiaLowLatencyAvailable() const;
    bool nvidiaLowLatencyActive() const;
    int latencyProfile() const;
    void setLatencyProfile(int value);
    void setFgLowQueue(bool value);

    double colorExposure() const;
    void setColorExposure(double v);
    double colorContrast() const;
    void setColorContrast(double v);
    double colorSaturation() const;
    void setColorSaturation(double v);
    double colorTemperature() const;
    void setColorTemperature(double v);

    bool reducedMotion() const;
    int uiDeviceGeneration() const;
    // main.cpp: a window's scene graph came back after its graphics device was lost.
    void noteUiDeviceRecreated(const QString& window);
    void setReducedMotion(bool value);
    QString defaultPage() const;
    void setDefaultPage(const QString& value);
    QString defaultPageLabel() const;
    QString initialPage() const;
    void setInitialPage(const QString& value);
    QString currentPage() const;
    void setCurrentPage(const QString& value);
    QString remotePlayState() const;
    QVariantList componentList() const;
    QVariantList readComponentList() const;
    QVariantList captureDevices() const;
    QString captureDeviceId() const;
    void setCaptureDeviceId(const QString& value);
    QString captureDeviceLabel() const;
    bool captureBlackmagicDevice() const;
    bool captureForceSdr() const;
    bool captureMagewellDevice() const;
    QString captureMagewellStatus() const;
    void setCaptureForceSdr(bool value);
    bool captureFlipVertical() const;
    void setCaptureFlipVertical(bool value);
    QVariantList captureFormats() const;
    QString captureFormatKey() const;
    QString captureFormatLabel() const;
    bool captureFormatCostHint() const;
    bool captureMjpegSelected() const;
    void setCaptureFormatKey(const QString& key);
    QVariantList captureResolutionOptions() const;
    QString captureResolutionId() const;
    void setCaptureResolutionId(const QString& id);
    QVariantList captureFrameRateOptions() const;
    int captureHiddenFrameRates() const;
    QString captureFrameRateId() const;
    void setCaptureFrameRateId(const QString& id);
    QVariantList capturePixelOptions() const;
    QString capturePixelId() const;
    void setCapturePixelId(const QString& id);
    QVariantList captureAudioInputs() const;
    QString captureAudioInputStatus() const;
    int captureAudioChoice() const;
    void setCaptureAudioChoice(int choice);
    QVariantList captureAudioLayouts() const;
    int captureAudioChannels() const;
    void setCaptureAudioChannels(int channels);
    int captureColorSpace() const;
    void setCaptureColorSpace(int value);
    int captureColorRange() const;
    // Resolved colour source of the running source, and the "HLG auto-detect" switch.
    QString fileColorSource() const;
    int iptvHlgMode() const;
    void setIptvHlgMode(int mode);
    void setCaptureColorRange(int value);
    double captureRequestedFps() const;
    void setCaptureRequestedFps(double value);
    int captureAudioIngress() const;
    void setCaptureAudioIngress(int value);
    int captureBufferMode() const;
    void setCaptureBufferMode(int value);
    bool captureQueryBusy() const;
    bool captureQueryTimedOut() const;
    QString captureStatus() const;
    QVariantMap screenOptions() const;
    // Declared here, in the public section: a Q_INVOKABLE above `public:` is
    // private to QML ("is not a function").
    Q_INVOKABLE void refreshCaptureTargets();
    QVariantList captureProfiles() const;
    Q_INVOKABLE bool saveCaptureProfile(const QString& name);
    Q_INVOKABLE bool removeCaptureProfile(const QString& name);
    Q_INVOKABLE bool loadCaptureProfile(const QString& name);
    Q_INVOKABLE void refreshCaptureDevices();
    bool captureVirtualAudioInstalled() const;
    bool captureVirtualAudioRemovalBlocked() const;
    bool captureVirtualAudioBusy() const;
    Q_INVOKABLE void setupCaptureVirtualAudio(bool uninstall);
    Q_INVOKABLE void openCaptureWindowsListen();
    Q_INVOKABLE void openCaptureVirtualAudioVendor();
    Q_INVOKABLE bool openCaptureDriverSettings(bool inputSelector = false);
    Q_INVOKABLE bool startCaptureSession();
    // 一键适配 (veyra/source/CaptureAutoAdapt.h): capture plans for the selected card and the
    // monitor Veyra is on. game: 0 unknown, 1 stable 60 fps, 2 stable 30, 3 30 with drops.
    // Returns {ready, busy, deviceCount, tier, tierLabel, display{width,height,refreshHz,hdr,hdrKnown,label}, plans[...]}.
    Q_INVOKABLE QVariantMap captureAutoAdapt(int game) const;
    // Writes the plan's format, colour (range back to automatic) and content rate in one go.
    Q_INVOKABLE bool applyCaptureAutoAdapt(const QString& key, int colorSpace, int contentRate);
    Q_INVOKABLE bool setScreenOption(const QString& key, const QVariant& value);
    Q_INVOKABLE bool startScreenCapture(bool cropPreview = false);
    Q_INVOKABLE bool applyScreenCrop(int left, int top, int right, int bottom);

    QVariantList screenTargets() const;
    QString screenTargetId() const;
    void setScreenTargetId(const QString& value);
    QString screenTargetLabel() const;

    QVariantList subtitleTracks() const;
    int subtitlePrimary() const;
    void setSubtitlePrimary(int index);
    int subtitleSecondary() const;
    void setSubtitleSecondary(int index);
    int subtitleOffsetMs() const;
    void setSubtitleOffsetMs(int ms);
    QString subtitleStatus() const;
    bool subtitleAligning() const;
    QString subtitleText() const;
    int subtitleBottomInset() const;
    void setSubtitleBottomInset(int value);
    Q_INVOKABLE void loadSubtitleDialog();
    Q_INVOKABLE bool loadSubtitleFile(const QString& path);
    Q_INVOKABLE void nudgeSubtitle(int deltaMs);
    Q_INVOKABLE void cycleSubtitle(bool secondary);
    Q_INVOKABLE void toggleSubtitles();
    Q_INVOKABLE void autoAlignSubtitle();

    QVariantMap ps5() const;
    bool ps5VideoActive() const;
    Q_INVOKABLE QVariantMap ps5StreamStatistics() const;
    QVariantList ps5Profiles() const;
    QObject* psnModel() const;
    QVariantMap ps5Control() const;
    QVariantMap ps5GyroAim() const;
    QObject* moonlightModel() const;
    bool moonlightCaptured() const;
    QObject* ps5Input() const;
    Q_INVOKABLE bool ps5CaptureKeyboard();
    uint64_t ps5InputTarget() const;
    bool moonlightStatsVisible() const;
    void setMoonlightStatsVisible(bool visible);
    Q_INVOKABLE void openMoonlightDialog();
    Q_INVOKABLE void moonlightCapture(bool on);
    Q_INVOKABLE void moonlightDisconnect();
    QObject* xboxModel() const;
    Q_INVOKABLE void openXboxDialog();
    Q_INVOKABLE void xboxDisconnect();
    Q_INVOKABLE bool xboxCaptureKeyboard();
    Q_INVOKABLE bool resyncXboxGamepad();
    Q_INVOKABLE void xboxControlSet(const QString& key, const QVariant& value);
    QVariantMap xboxControl() const;
    bool xboxControlV2() const;
    uint64_t xboxInputTarget() const;
    Q_INVOKABLE void ps5Load();
    Q_INVOKABLE bool ps5Set(const QString& key, const QVariant& value);
    QVariantList gamepadButtonMap() const;
    Q_INVOKABLE bool setGamepadButton(int source, int target);
    Q_INVOKABLE bool resetGamepadButtonMap();
    Q_INVOKABLE void ps5SelectProfile(const QString& id);
    Q_INVOKABLE void ps5Scan();
    Q_INVOKABLE void ps5Pair(const QString& pin);
    Q_INVOKABLE bool ps5Connect();
    Q_INVOKABLE void ps5Wake();
    Q_INVOKABLE void ps5Forget();
    Q_INVOKABLE void ps5OpenAccountChecker();
    QVariantMap ps5LoginPrompt() const;
    Q_INVOKABLE bool ps5SendLoginPin(const QString& requestId,const QString& pin);
    Q_INVOKABLE bool ps5SubmitLoginPin(const QString& pin,const QString& requestId);
    Q_INVOKABLE bool ps5CancelLoginPin(const QString& requestId);
    Q_INVOKABLE bool ps5EndStream(bool standby);
    Q_INVOKABLE void ps5ToggleMicMute();
    Q_INVOKABLE void ps5Cancel();
    Q_INVOKABLE void ps5Calibrate();
    // key: enabled | background (saved preferences ps5CaptureControl / ps5ControlBackground).
    Q_INVOKABLE void ps5ControlSet(const QString& key, const QVariant& value);
    Q_INVOKABLE void ps5GyroAimSet(const QString& key, const QVariant& value);
    Q_INVOKABLE void ps5L2AutoCalibrate();
    Q_INVOKABLE void ps5ControlRestart();
    QString remotePlayHost() const;
    void setRemotePlayHost(const QString& value);
    QString remotePlayPin() const;
    void setRemotePlayPin(const QString& value);

    QVariantMap preferences() const;
    bool launchAtLogin() const;
    Q_INVOKABLE void setLaunchAtLogin(bool enabled);
    QString gpuPriorityMode() const;
    QString gpuPriorityStatus() const;
    QString nvidiaPowerProfileMode() const;
    bool nvidiaDrsRestartPending() const;
    bool enhancementPrewarmAvailable() const;
    QString uiLanguage() const;
    // main.cpp hands over the QML engine so a language change retranslates the scene.
    void setQmlEngine(QQmlEngine* engine);
    Q_INVOKABLE void rememberWindowSize(int width, int height);
    Q_INVOKABLE bool setPreference(const QString& key, const QVariant& value);
    // Available area (taskbar excluded) of the screen holding a point, or of the screen the
    // pointer is on at start. QML's Screen.desktopAvailable* span the whole virtual desktop,
    // which centred the window across two of three monitors (field report 2026-10-01).
    Q_INVOKABLE QRect screenAvailableAt(int x, int y) const;
    Q_INVOKABLE QVariantList fullscreenDisplays() const;
    Q_INVOKABLE QString fullscreenDisplayId(QObject* window) const;
    Q_INVOKABLE bool placeFullscreenWindow(QObject* window, const QString& display, const QRect& restoreGeometry) const;
    Q_INVOKABLE QRect launchScreenAvailable() const;
    QString screenshotDirectory() const;
    QString hdrScreenshotMode() const;
    QString lastScreenshot() const;
    QString dataDirectory() const;
    QString logFile() const;
    Q_INVOKABLE void chooseScreenshotDirectory();
    QVariantMap shortcuts() const;
    Q_INVOKABLE bool setShortcut(const QString& action, const QString& sequence);
    Q_INVOKABLE void resetShortcuts();
    int uiScaleActive() const;
    bool obsGameCaptureActive() const;
    bool srTargetFollowDisplay() const;
    void setSrTargetFollowDisplay(bool follow);
    // G2a: applies the monitor's SR target when following; returns the chosen UI index or 0.
    int applyDisplaySrTarget();
    bool obsCompatActive() const;
    bool overlayCompatActive() const;
    bool softwareUiActive() const;
    // RivaTuner Statistics Server is running now (gfx::rivaTunerRunning).
    Q_INVOKABLE bool rivaTunerRunning() const;
    // An overlay that 监控软件兼容 reacts to is running now: RTSS, NVIDIA's in-game overlay
    // or GamePP (gfx/PresentationHooks.h).
    Q_INVOKABLE bool presentationOverlayRunning() const;
    Q_INVOKABLE void openFeedbackPage();
    Q_INVOKABLE void openReleasesPage();
    // 设置 → 赞助作者: opens the author's page for `id` (douyin, x, github,
    // youtube, kofi) in the browser. The addresses live here; any other id does nothing.
    Q_INVOKABLE bool openSponsorLink(const QString& id);
    QObject* updates() const;
    QObject* gameSubUpdates() const { return gameSubUpdates_; }
    QObject* perfDiagnostics() const;
    // The same object for main(): command-line automation and exit handling.
    PerfDiagnostics* diagnosticsSession() const { return perfDiagnostics_; }
    QVariantList audioDevices() const;
    QVariantList gpuMonitorChoices() const;
    QString computeGpuHint() const;
    QString gpuMonitorName() const;
    QString audioOutputStatus() const;
    bool audioOutputFallback() const;
    Q_INVOKABLE void refreshAudioDevices();
    Q_INVOKABLE void openScreenshotDirectory();
    Q_INVOKABLE void openLogFolder();
    Q_INVOKABLE void openDataFolder();
    QString appName() const;
    QString version() const;

    // --- property accessors (Q_PROPERTY READ targets) -----------------------
    // Split into read-only and read-write so a reviewer can see at a glance
    // which values the UI can command and which it can only display.
    bool deinterlaceAvailable() const;
    QString statusText() const;
    bool timelineSeekable() const;
    QVariantMap liveTimeshift() const;
    Q_INVOKABLE double timelineSeconds(double fraction) const;
    Q_INVOKABLE void returnToLive();
    bool running() const;
    bool paused() const;
    bool failed() const;
    bool isImage() const;
    bool isCapture() const;
    bool hasSource() const;
    bool openingSource() const;
    bool captureEnhancementLoading() const;
    bool nrPreparing() const;
    double position() const;
    double duration() const;
    double progress() const;
    QString positionText() const;
    QString durationText() const;

    QString sourceName() const;
    int thumbnailGeneration() const;
    QString sourceSummary() const;
    int sourceWidth() const;
    int sourceHeight() const;
    double sourceFps() const;
    int sourceRotation() const;
    int previewRotation() const;
    Q_INVOKABLE void rotatePictureClockwise();
    double sourceAspect() const;
    double previewAspect() const;

    double submitFps() const;
    bool submitFpsKnown() const;
    double submitLowFps() const;
    bool submitLowFpsKnown() const;
    bool scanoutStatsActive() const;
    double scanoutFps() const;
    bool scanoutFpsKnown() const;
    double scanoutLowFps() const;
    bool scanoutLowFpsKnown() const;
    bool scanoutComposed() const;
    double scanoutDrops() const;
    double scanoutRepeats() const;
    QString scanoutFpsHint() const;
    QString scanoutLowFpsHint() const;
    double lateMs() const;
    double lateP95Ms() const;
    QString metricsSummary() const;
    bool nrActive() const;
    bool nrAutoActive() const;
    int nrAutoPercent() const;
    QString nrAutoStatus() const;
    bool srActive() const;
    bool fgActive() const;
    bool captureRecovering() const;
    double captureFps() const;
    double captureDropped() const;
    QString backendWarning() const;

    bool applying() const;
    double volume() const;
    double maximumVolume() const;
    void setVolume(double value);
    bool muted() const;
    void setMuted(bool value);
    double playbackSpeed() const;
    double playbackRate() const;
    double minimumPlaybackRate() const;
    double maximumPlaybackRate() const;
    void setPlaybackRate(double rate);

    bool nrEnabled() const;
    int selectedNrLayer() const;
    void setSelectedNrLayer(int index);
    void setNrEnabled(bool value);
    bool srEnabled() const;
    void setSrEnabled(bool value);
    int fgMultiplier() const;
    void setFgMultiplier(int value);
    bool lowLatency() const;
    void setLowLatency(bool value);
    bool nrTemporal() const;
    void setNrTemporal(bool value);
    // Stage-5 output stabiliser (anti-flicker). Global rather than per-node:
    // it runs once, after the whole NR stack and the residual composite.
    double nrHoldStrength() const;
    int nrReuseMode() const;
    void setNrReuseMode(int value);
    bool nrReuseActive() const;
    QString nrReuseStatus() const;
    void setNrHoldStrength(double value);
    double nrHoldTolerance() const;
    void setNrHoldTolerance(double value);
    bool videoHdr() const;
    void setVideoHdr(bool value);
    bool hdrCurve() const;
    void setHdrCurve(bool enabled);
    QVariantMap hdrCurveParams() const;
    Q_INVOKABLE bool setHdrCurveParameter(const QString& key, double value);
    bool hdrMetadataEnabled() const;
    void setHdrMetadataEnabled(bool enabled);
    QVariantMap hdrMetadataParams() const;
    Q_INVOKABLE bool setHdrMetadataParameter(const QString& key, double value);
    // Commit + re-assert the tuning in the places the session capture reads, so a
    // change takes effect and survives a restart (the same trap the earlier
    // per-scene brightness block hit: a plain commit left it out of the pending
    // settings the session is written from).
    bool commitHdrTuning(engine::EnhancementSettings settings);
    QString hdrTuningPreset() const;
    Q_INVOKABLE bool applyHdrTuningPreset(const QString& id);
    // Custom: apply the recommendation above in one click.
    Q_INVOKABLE bool applyRecommendedHdrTuning();
    // Custom: forget every remembered display profile (the current device is kept
    // and re-learned from the settings in use).
    Q_INVOKABLE void forgetHdrDisplayProfiles();
    Q_INVOKABLE bool applyHdrAxesPreset(const QString& content, const QString& environment);
    Q_INVOKABLE bool setHdrDial(const QString& key, int level);
    Q_INVOKABLE void forgetHdrTitles();
    // The strength dial and the display peak (stored next to the baseline).
    int hdrCurveStrength() const;
    void setHdrCurveStrength(int percent);
    int hdrDisplayPeakNits() const;
    void setHdrDisplayPeakNits(int nits);
    QVariantMap hdrDisplayInfo() const;
    // Custom: see the hdrSourceInfo/hdrRecommendation/hdrPeakWarning properties.
    QVariantMap hdrSourceInfo() const;
    QVariantMap hdrRecommendation() const;
    bool sourceIsSdr() const;
    unsigned effectiveHdrDisplayPeakNits() const;
    QVariantMap hdrPeakWarning() const;
    int hdrDisplayProfileCount() const;
    QString hdrPresetMode() const;
    QString hdrAppliedFrom() const;
    void setHdrAppliedFrom(const QString& from);
    void setHdrPresetMode(const QString& mode);
    QVariantMap hdrAxes() const;
    QVariantMap hdrAxesMatch() const;
    QVariantMap hdrDials() const;
    QVariantMap hdrCurveGraph() const;
    QVariantMap hdrCurveCoverage() const;
    Q_INVOKABLE void observeHdrCoverage(bool on);
    bool hdrTitleMemory() const;
    void setHdrTitleMemory(bool on);
    bool hdrAutoRecommend() const;
    void setHdrAutoRecommend(bool on);
    int hdrTitleCount() const;
    void syncHdrTitleProfile();
    void flushHdrMemory();
    bool loadHdrTitleProfile(const QString& title);
    bool storeHdrTitleProfile(const QString& title);
    bool loadHdrProfile(const QString& id);
    bool storeHdrProfile(const QString& id);
    QString hdrDisplayProfileId() const;
    void syncHdrDisplayProfile();
    QVariantMap videoHdrParams() const;
    Q_INVOKABLE bool setVideoHdrParameter(const QString& key, double value);
    bool videoDenoiseEnabled() const;
    void setVideoDenoiseEnabled(bool enabled);
    QVariantMap videoDenoiseParams() const;
    Q_INVOKABLE bool setVideoDenoiseStrength(const QString& channel, double value);
    bool antiAliasEnabled() const;
    void setAntiAliasEnabled(bool enabled);
    QVariantMap antiAliasParams() const;
    Q_INVOKABLE QVariantMap antiAliasParamsAt(int index) const;
    QVariantList beautyLayers() const;
    QVariantMap beautyDetection() const;
    QString beautyStatus() const;
    // `index` is the chain node index (node mode cards, list layers alike).
    Q_INVOKABLE QVariantMap beautyParamsAt(int index) const;
    Q_INVOKABLE bool setBeautyParameterAt(int index, const QString& key, double value);
    // List mode: a copy right behind the layer; a move within the beauty group.
    Q_INVOKABLE int duplicateBeautyLayer(int index);
    Q_INVOKABLE bool moveBeautyLayer(int index, int delta);
    // natural / light / restore / restoreNatural: the sub-switches and values they set.
    Q_INVOKABLE bool applyBeautyPreset(int index, const QString& preset);
    Q_INVOKABLE bool setBeautyDetection(const QString& key, double value);
    bool beautyAnyEnabled() const;
    // List group switch: every layer off, and on again the layers that were on.
    Q_INVOKABLE bool setAllBeautyEnabled(bool enabled);
    // Back to the defaults (both sub-functions off); the switch stays as it is.
    Q_INVOKABLE bool resetBeautyLayer(int index);
    Q_INVOKABLE bool setAntiAliasParameter(const QString& key, double value);
    Q_INVOKABLE bool setAntiAliasParameterAt(int index, const QString& key, double value);
    int nrStyle() const;
    void setNrStyle(int value);
    double nrIntensity() const;
    void setNrIntensity(double value);
    double nrTone() const;
    void setNrTone(double value);
    double nrStructure() const;
    void setNrStructure(double value);
    double nrSkin() const;
    void setNrSkin(double value);
    bool nrAutoMask() const;
    void setNrAutoMask(bool value);
    bool nrUiCorrection() const;
    void setNrUiCorrection(bool value);
    int videoSrQuality() const;
    void setVideoSrQuality(int value);
    int dlssSrModel() const;
    void setDlssSrModel(int value);
    int fsrSrSharpness() const;
    void setFsrSrSharpness(int value);
    int fsrSrVersion() const;
    void setFsrSrVersion(int value);
    QString fsrSrProviderText() const;
    int vsrStrength() const;
    void setVsrStrength(int value);
    int nisSharpness() const;
    void setNisSharpness(int value);
    QVariantList dlssSrModelChoices() const;
    int srPrescale() const;
    bool dualSrEnabled() const;
    void setDualSrEnabled(bool enabled);
    int dualSrTargetIndex() const;
    void setDualSrTargetIndex(int index);
    int dualSrQuality() const;
    void setDualSrQuality(int quality);
    void setSrPrescale(int value);
    int srOutput() const;
    void setSrOutput(int value);
    bool smartSr() const;
    void setSmartSr(bool enabled);
    int smartSrLimit() const;
    void setSmartSrLimit(int height);
    int smartSrFile() const;
    QVariantList smartSrFileHeights() const;
    void setSmartSrFile(int value);
    Q_INVOKABLE void enableSmartSrOneClick();
    Q_INVOKABLE void enableDeblurSrOneClick();
    bool protectionEnabled() const;
    void setProtectionEnabled(bool value);
    QVariantMap protectionState() const;
    QVariantMap exclusionState() const;
    QVariantMap nrStabilizerState() const;
    bool exclusionOverlayVisible() const;
    void setExclusionOverlayVisible(bool visible);
    Q_INVOKABLE void selectExclusionRegion(int index);
    Q_INVOKABLE bool beginExclusionMove(double x,double y);
    Q_INVOKABLE void updateExclusionMove(double x,double y);
    Q_INVOKABLE bool endExclusionMove(bool commit);
    Q_INVOKABLE bool beginMaskDraw(bool hud,const QString& shape);
    Q_INVOKABLE bool setMaskFeather(bool hud,double pixels);
    Q_INVOKABLE bool removeMaskRegion(bool hud,int index);
    Q_INVOKABLE bool clearMaskRegions(bool hud);
    Q_INVOKABLE bool setStabilizerParameter(int index,const QString& key,double value);
    Q_INVOKABLE bool setProtectionRegion(double left, double top, double right, double bottom, double feather);
    bool colorEnabled() const;
    void setColorEnabled(bool value);
    int audioOffsetMs() const;
    void setAudioOffsetMs(int value);
    int audioSyncMode() const;
    void setAudioSyncMode(int value);
    bool audioSyncLive() const;
    double audioCompensationMs() const;
    double gpuUtilization() const;
    bool gpuUtilizationKnown() const;
    QString runStatus() const;
    QString runStatusLevel() const;
    QString runStatusDetail() const;
    QString runStatusAction() const;
    QString runStatusHint() const;
    QStringList runOptions() const;
    double effectiveOutputFps() const;
    double outputRateRatio() const;
    QVariantList frameTimes() const;
    int flowQuality() const;
    int hdrOutputMode() const;
    void setHdrOutputMode(int value);
    int fgMotionSource() const;
    void setFgMotionSource(int value);
    int srMotionSource() const;
    void setSrMotionSource(int value);
    int nrMotionSource() const;
    void setNrMotionSource(int value);
    bool nrUsesOpticalFlow() const;
    int nvidiaFlowGrid() const;
    void setNvidiaFlowGrid(int value);
    int activeNvidiaFlowGrid() const;
    void setFlowQuality(int value);
    bool amdFlowHalf() const;
    void setAmdFlowHalf(bool value);
    bool amdFlowPyramid() const;
    void setAmdFlowPyramid(bool value);
    bool amdFlowObject() const;
    void setAmdFlowObject(bool value);
    bool amdFlowObjectForcesMotion() const;
    bool edgeAegis() const;
    void setEdgeAegis(bool value);
    bool edgeRepair() const;
    void setEdgeRepair(bool value);
    bool fgAntiFlicker() const;
    void setFgAntiFlicker(bool value);
    bool dlssgLite() const;
    void setDlssgLite(bool value);
    bool vfgAutoRegulate() const;
    void setVfgAutoRegulate(bool value);
    bool fgSmooth() const;
    void setFgSmooth(bool value);
    bool fgAdaptive() const;
    void setFgAdaptive(bool value);
    bool pacingRepair() const;
    void setPacingRepair(bool value);
    bool hudAllEffects() const;
    void setHudAllEffects(bool value);
    bool hudLock() const;
    void setHudLock(bool value);
    int hudProtect() const;
    void setHudProtect(int value);
    bool subtitleHold() const;
    void setSubtitleHold(bool value);
    bool dynamicHud() const;
    void setDynamicHud(bool value);
    bool dlssgLiteAvailable() const;
    QString dlssgLiteHint() const;
    int contentRate() const;
    void setContentRate(int value);
    int displaySync() const;
    void setDisplaySync(int value);
    bool variableRefresh() const;
    QObject* nvidiaVrrProfile() const { return nvidiaVrrProfile_; }
    QObject* liveTranslation() const;
    bool gameSubEnabled() const;
    void setGameSubEnabled(bool enabled);
    QString gameSubStatus() const;
    QVariantMap gameSubCaption() const;
    QVariantMap gameSubMusic() const;
    QVariantMap gameSubPolice() const;
    QUrl gameSubHudSource() const;
    Q_INVOKABLE QVariantMap videoOverlayLayout(double width, double height, double pixelRatio) const;
    QString gameSubDatabaseName() const;
    QString gameSubDirectory() const;
    Q_INVOKABLE bool openGameSubDirectory() const;
    int gameSubOffsetMs() const;
    void setGameSubOffsetMs(int offsetMs);
    int gameSubDisplayMode() const;
    void setGameSubDisplayMode(int mode);
    int gameSubNpcMode() const;
    void setGameSubNpcMode(int mode);

    void setVariableRefresh(bool value);
    int vrrState() const;
    QString vrrHint() const;
    int displayHdr() const;
    double displayRefreshHz() const;
    QString vrrSummary() const;
    bool displayChecking() const;
    Q_INVOKABLE void recheckDisplay();
    QString fgDisplayHint() const;
    QString fgEffectiveBadge() const;
    QString fgEffectiveDetail() const;
    bool fgOverBudget() const;
    QString fgDowngradeLabel() const;
    Q_INVOKABLE bool applyFgDowngrade();
    bool vfgAdaMediumLocked() const;
    bool isAdaGpu() const;
    Q_INVOKABLE bool clearVfgAdaMediumLock();
    QVariantList scenarioPresets() const;
    Q_INVOKABLE bool applyScenarioPreset(const QString& id);
    Q_INVOKABLE void setPresentationFullscreen(bool value);
    bool fullscreenMemorySafe() const;
    int outputRateMode() const;
    void setOutputRateMode(int value);
    double outputCustomFps() const;
    void setOutputCustomFps(double value);
    bool presentationOwned() const;
    QString presentationStatus() const;
    int compareMode() const;
    void setCompareMode(int value);
    bool compareBase() const;
    void setCompareBase(bool value);
    double compareSplit() const;
    int aspectMode() const;
    void setAspectMode(int value);
    double viewZoom() const;
    void setViewZoom(double value);
    double viewPanX() const;
    void setViewPanX(double value);
    double viewPanY() const;
    void setViewPanY(double value);
    Q_INVOKABLE void resetPreviewView();
    Q_INVOKABLE void applyQuickCropPreset(const QString& id);
    int adaptivePreservation() const;
    void setAdaptivePreservation(int value);
    int adaptiveZoom() const;
    void setAdaptiveZoom(int value);
    double audioSkewMs() const;
    bool audioSkewKnown() const;
    QString exportSizeEstimate() const;
    QVariantMap lastSource() const;
    QString sourceKind() const;
    QString sourceTitle() const;
    QString sourceFormatText() const;
    QString sourceRateText() const;
    bool colourCanUndo() const;
    bool colourCanRedo() const;
    bool colourCanPaste() const;
    Q_INVOKABLE bool colourUndo();
    Q_INVOKABLE bool colourRedo();
    Q_INVOKABLE void colourCopy();
    Q_INVOKABLE bool colourPaste();
    QVariantList exportItems() const;
    QObject* exportQueueModel() const;
    int exportContainer() const;void setExportContainer(int value);
    int exportReadyCount() const;
    QVariantList exportTracks() const;
    int exportAudioPolicy() const;int exportSubtitlePolicy() const;
    bool exportSelectionEditable() const;
    bool exportCompletionSound() const;void setExportCompletionSound(bool enabled);
    Q_INVOKABLE void addExportFiles(const QStringList& paths);
    Q_INVOKABLE void addCurrentExportFile();
    Q_INVOKABLE void previewExportItem(qulonglong id);
    Q_INVOKABLE void setExportTrackPolicy(bool audio,int policy);
    Q_INVOKABLE void toggleExportTrack(bool audio,int index,bool keep);
    Q_INVOKABLE void clearFinishedExportItems();
    Q_INVOKABLE QString fileThumbnailId(const QString& path, double seconds) const;
    QString capturePreviewUrl() const;
    QString captureSignalText() const;
    QString captureSignalLevel() const;
    QString liveOpeningText() const;
    bool networkActive() const;
    bool networkHolding() const;
    QString networkSummary() const;
    QString networkNotice() const;
    Q_INVOKABLE void importPresetDialog();
    Q_INVOKABLE bool importPreset(const QString& path);
    Q_INVOKABLE void exportPresetDialog(int index);
    Q_INVOKABLE bool exportPreset(int index, const QString& path);
    // Split position from a pointer on the picture host (fractions of the host).
    Q_INVOKABLE void setCompareSplitAt(double hostFractionX);
    Q_INVOKABLE void resumeLastSource();
    void autoResumeLastSource(bool allowCapture);
    // List mode: an NR layer's model and residual back to their defaults.
    Q_INVOKABLE bool resetNrLayer(int index);
    QVariantList protectionRegions() const;
    QString protectionDrawShape() const;
    // Drawing on the picture: arm with "rect"/"ellipse" ("" cancels), then
    // report the drag in picture-host pixels; commit adds the region.
    Q_INVOKABLE bool beginProtectionDraw(const QString& shape);
    Q_INVOKABLE void updateProtectionDraw(double x0, double y0, double x1, double y1);
    Q_INVOKABLE bool commitProtectionDraw(double x0, double y0, double x1, double y1);
    Q_INVOKABLE bool removeProtectionRegion(int index);
    Q_INVOKABLE bool clearProtectionRegions();
    Q_INVOKABLE bool setProtectionFeather(double pixels);

    QVariantList chain() const;
    QVariantList nodeConnections() const;
    QVariantList nrLayers() const;
    Q_INVOKABLE bool setNrLayerParameter(int index, const QString& key, double value);
    Q_INVOKABLE bool setColourAfterNr(bool after);
    Q_INVOKABLE QVariantList nrModelLabAxes(int index, int model) const;
    Q_INVOKABLE bool setNrModelLabEnabled(int index, int model, bool enabled);
    Q_INVOKABLE bool setNrModelLabAxis(int index, int model, int id, double value);
    Q_INVOKABLE bool setNrModelLabAxesBatch(int index, int model, const QVariantList& edits, bool preview = false);
    Q_INVOKABLE bool resetNrModelLab(int index, int model, int group);
    Q_INVOKABLE bool undoNrModelLab(int index, int model);
    Q_INVOKABLE bool copyNrModelLabRecipe(int index, int model);
    Q_INVOKABLE bool pasteNrModelLabRecipe(int index, int model, int legacySlot);
    int nrLabPreviewMode() const;
    Q_INVOKABLE bool setNrLabPreviewMode(int mode, int index, int model);
    Q_INVOKABLE QString nrModelLabStatus(int model) const;
    Q_INVOKABLE QString nrAutoSelectionReason(int index) const;
    QVariantList effectCatalog() const;
    QString chainError() const;
    bool chainValid() const;
    int nodeMode() const;
    void setNodeMode(int mode);

    QVariantList recentFiles() const;
    QVariantList presets() const;
    QString currentPresetName() const;
    QVariantList audioTracks() const;
    int selectedAudioTrack() const;
    void setSelectedAudioTrack(int index);
    bool hasCaptureSession() const;
    QString captureSessionSummary() const;
    QString colorStatus() const;
    QString videoHdrStatus() const;
    bool hdrOutputActive() const;

    bool exportRunning() const;
    bool exportPaused() const;
    double exportProgress() const;
    QString exportStatus() const;
    QString exportTarget() const;
    int exportEncoded() const;
    int exportGenerated() const;
    bool exportHevc() const;
    void setExportHevc(bool value);
    int exportBitrateMbps() const;
    void setExportBitrateMbps(int value);
    int exportRateControl() const;
    void setExportRateControl(int value);
    double exportEtaSeconds() const;
    int exportQueueCount() const;
    int exportQueueFailures() const;
    bool imageBatchActive() const;
    int imageBatchDone() const;
    int imageBatchTotal() const;
    int imageBatchFailures() const;
    QString imageBatchStatus() const;
    // The processed frame on screen, saved as PNG/JPEG (JXR for HDR output).
    Q_INVOKABLE void saveFrameDialog();
    Q_INVOKABLE void exportImagesDialog();
    Q_INVOKABLE bool startImageBatch(const QStringList& files, const QString& folder);
    Q_INVOKABLE void cancelImageBatch();
    QString exportQueueFailure() const;
    QString exportPresetName() const;
    int exportSrTargetIndex() const;
    void setExportSrTargetIndex(int index);
    double exportTrimStart() const;
    void setExportTrimStart(double seconds);
    double exportTrimEnd() const;
    void setExportTrimEnd(double seconds);
    int srTargetIndex() const;
    QString srTargetLabel() const;
    void setSrTargetIndex(int index);
    QVariantList presetChoices() const;
    QVariantList presetSaveParts() const;
    int defaultPresetIndex() const;
    QVariantList colourParameters() const;
    QVariantList colourGroups() const;
    int selectedColourLayer() const;
    void setSelectedColourLayer(int index);
    QVariantMap colourState() const;
    Q_INVOKABLE double colourParameter(const QString& name) const;
    Q_INVOKABLE bool setColourParameter(const QString& name, double value);
    Q_INVOKABLE bool resetColourParameter(const QString& name);
    Q_INVOKABLE bool setColourCurve(int channel, const QVariantList& points);
    Q_INVOKABLE bool setColourWheel(int zone, double hue, double saturation, double luminance);
    Q_INVOKABLE bool setColourOption(const QString& name, int value);
    Q_INVOKABLE bool resetColourGroup(int group);
    QVariantList lutLibrary() const;
    QVariantList colourLooks() const;
    Q_INVOKABLE void importLutDialog();
    Q_INVOKABLE bool importLut(const QString& path);
    // Empty name clears the LUT from the selected Color node.
    Q_INVOKABLE bool setColourLut(const QString& name);
    Q_INVOKABLE bool saveColourLook(const QString& name, bool replace);
    Q_INVOKABLE bool applyColourLook(int index);
    Q_INVOKABLE bool deleteColourLook(int index);
    Q_INVOKABLE void importColourLookDialog();
    Q_INVOKABLE bool importColourLook(const QString& path);
    Q_INVOKABLE void exportColourLookDialog(int index);
    Q_INVOKABLE bool exportColourLook(int index, const QString& path);

    // The native HWND the engine presents into. The UI creates it as a child
    // window of the QML window and hands it over; the bridge never draws QML
    // into it and Qt never touches its swapchain.
    void attachVideoWindow(qulonglong nativeHandle);

    // Run immediately before the engine opens a source. The presenter reads the
    // host window's client size once, when it initialises, and builds the
    // swapchain from it; a window that is still 0x0 at that moment yields a 1x1
    // surface that never recovers. The UI supplies this hook so the geometry is
    // settled at the one moment that matters, instead of racing a timer.
    void setPreOpenHook(std::function<void()> hook);

    // --- commands exposed to QML -------------------------------------------
    // Every one returns immediately; none touches the GPU or waits for the
    // engine.
    Q_INVOKABLE void openFileDialog();
    Q_INVOKABLE void openNetworkDialog();
    Q_INVOKABLE bool openNetworkAddress(const QString& address);
    // Online streaming (Bilibili / YouTube / Twitch) direct-URL playback & controls.
    QVariantMap onlineStreamState() const;
    QVariantMap bilibiliAuth() const;
    QVariantMap onlineResolverTools() const;
    bool danmakuEnabled() const;
    void setDanmakuEnabled(bool enabled);
    Q_INVOKABLE QVariantMap classifyOnlineUrl(const QString& url) const;
    Q_INVOKABLE void cancelOnlineResolve();
    Q_INVOKABLE bool retryLastOnlineStream();
    Q_INVOKABLE void dismissOnlineError();
    Q_INVOKABLE bool selectOnlineQuality(int index);
    Q_INVOKABLE void startBilibiliQrLogin();
    Q_INVOKABLE void cancelBilibiliQrLogin();
    Q_INVOKABLE void logoutBilibili();
    Q_INVOKABLE void refreshOnlineResolverTools();
    Q_INVOKABLE void installOnlineResolverTools();
    Q_INVOKABLE void cancelOnlineResolverInstall();
    Q_INVOKABLE void chooseOnlineToolPath(const QString& toolId);
    Q_INVOKABLE void clearOnlineToolPath(const QString& toolId);
    Q_INVOKABLE void openOnlineSettings();
    // Direct entrypoint used by online resolvers and E2E tests to launch a resolved stream
    // (separate DASH audio, site headers, 403 refresh callback, post-refresh external subtitles).
    bool openResolvedOnlineStream(const media::OnlineStreamResult& result,
                                  double startPositionSec = -1.0,
                                  std::shared_ptr<media::StreamRefreshCallback> customRefresh = {});
    // Pushes live or test danmaku items directly into Layer 2 post-VFG overlay.
    void pushDanmakuItem(const media::DanmakuItem& item);
    // Custom (Chrome bridge): pull the player window to the foreground. The
    // browser extension calls this before every /play so a click always shows
    // the picture, even when Veyra was behind the browser.
    Q_INVOKABLE void bringToFront();
    Q_INVOKABLE void openPath(const QString& path);
    Q_INVOKABLE void openMedia(const QString& path, double startPositionSec = -1.0,
                               const QString& subtitlePath = QString());
    Q_INVOKABLE void openCaptureDialog();
    // Reopens the last capture session with the same device and format.
    Q_INVOKABLE void resumeCaptureSession();
    Q_INVOKABLE void openPs5Dialog();
    Q_INVOKABLE void openScreenCaptureDialog();
    Q_INVOKABLE void openAudioDialog();
    Q_INVOKABLE void openSubtitleDialog();
    Q_INVOKABLE void togglePlayPause();
    Q_INVOKABLE void setPaused(bool pause);
    Q_INVOKABLE void stopPlayback();
    Q_INVOKABLE void seekTo(double seconds);
    Q_INVOKABLE void seekBy(double seconds);
    QJsonObject playbackStatus() const;
    // V held down: the engine shows the unprocessed frame until release
    // (AppShell holdOriginal -> engine.comparison(1, false)).
    Q_INVOKABLE void holdOriginal(bool held);
    // A dropped file (AppShell WM_DROPFILES): a local file URL goes to openPath.
    Q_INVOKABLE void openUrl(const QUrl& url);
    // UI events the shell logs (fullscreen, lock) under the given channel.
    Q_INVOKABLE void logUi(const QString& channel, const QString& text);
    // Limits a window's pointer input and clip region (QWindow::setMask); the
    // fullscreen/minimal floating bar uses a rounded base pill plus optional
    // headroom above it for hover tooltips, thumbnail peeks, or open menus.
    Q_INVOKABLE void setWindowMask(QObject* window, const QRectF& rect, qreal radius = 0.0,
                                   const QRectF& extraRect = QRectF());
    Q_INVOKABLE void stepFrame(int direction);
    Q_INVOKABLE bool takeScreenshot();
    // Recording: the 3 second countdown lives in the interface, the engine
    // only opens the file when the request reaches it.
    // source names the trigger in the log ("shortcut", "pro-button", "game-hotkey").
    Q_INVOKABLE bool startRecording(const QString& source = QString());
    Q_INVOKABLE void setVirtualCameraEnabled(bool enabled);
    Q_INVOKABLE void uninstallVirtualCamera();
    Q_INVOKABLE void installVirtualCamera();
    bool virtualCameraEnabled()const;
    QVariantMap virtualCameraState()const;
    int virtualCameraFps()const;
    void pollVirtualCamera();
    Q_INVOKABLE bool setRecordingPaused(bool paused);
    Q_INVOKABLE void excludeRecordingIndicator(QObject* window) const;
    Q_INVOKABLE bool stopRecording(const QString& source = QString());
    Q_INVOKABLE void toggleRecording(const QString& source = QString());
    Q_INVOKABLE void chooseRecordingDirectory();
    Q_INVOKABLE void openRecordingDirectory();
    // Writes what the replay buffer holds now (source as for recording).
    Q_INVOKABLE bool saveReplay(const QString& source = QString());
    void attachLocalCaptureControl(PlaybackServer& server);
    bool localCaptureControlAvailable() const;
    bool localCaptureControlEnabled() const;
    Q_INVOKABLE void setLocalCaptureControlEnabled(bool enabled);
    Q_INVOKABLE void copyLocalCaptureConnection();
    // Lists the recording endpoints for the microphone choice.
    Q_INVOKABLE void refreshMicrophones();
    bool recording() const;
    QVariantMap recordingState() const;
    Q_INVOKABLE void updateDisplayHud(const QVariantMap& state);
    Q_INVOKABLE void updateCaptureHud(const QVariantMap& state);
    Q_INVOKABLE void updateRecordingHud(const QVariantMap& state);
    QString recordingDirectory() const;
    int recordingBitrateMbps() const;
    int recordingFpsLimit() const;
    bool recordingHevc() const;
    bool recordingAudio() const;
    bool recordingMicrophone() const;
    QString recordingMicrophoneId() const;
    bool recordingMicrophoneTrack() const;
    QVariantList microphoneDevices() const;
    bool replayEnabled() const;
    int replaySeconds() const;
    QVariantMap replayState() const;
    Q_INVOKABLE void chooseExportPath();
    // The export target without the dialog (the dialog's result, or --export-out in a test).
    void setExportPath(const QString& path);
    Q_INVOKABLE void startExport();
    Q_INVOKABLE void enqueueExportFile(const QString& input, const QString& output);
    Q_INVOKABLE void addExportFilesDialog();
    Q_INVOKABLE void cancelExport();
    Q_INVOKABLE void pauseExport(bool paused);
    Q_INVOKABLE void quit();
    Q_INVOKABLE void restartApplication();
    Q_INVOKABLE void restartForOverlayCompatibility();
    // Returns this page's controls to the engine defaults (the design's
    // "重置本页"); it does not touch presets or other pages.
    Q_INVOKABLE void resetCurrentPage();

    // Chain editing. The validator decides whether an edit is allowed where it
    // was asked (frame generation is pinned last, RTX Video HDR immediately
    // before it) and reports why when it is not.
    Q_INVOKABLE int addEffect(const QString& type, bool residualStack = false);
    // 自动配置 (AutoTuneDialog.qml): one sample of the running session - cumulative frame-flow
    // counters (callers difference two samples), present rate, 1% low, FG step-down and GPU load.
    Q_INVOKABLE QVariantMap autoTuneSample() const;
    Q_INVOKABLE int duplicateNrLayer(int index);
    Q_INVOKABLE int nodeIndexForId(uint id) const;
    Q_INVOKABLE int duplicateNode(uint id);
    Q_INVOKABLE bool resetNode(uint id);
    Q_INVOKABLE bool connectNodes(uint from, uint to);
    Q_INVOKABLE bool disconnectNode(uint from);
    Q_INVOKABLE bool insertNodeAfter(uint id, uint after);
    Q_INVOKABLE bool removeEffect(int index);
    Q_INVOKABLE bool moveEffect(int from, int to);
    Q_INVOKABLE bool setEffectEnabled(int index, bool enabled);
    // Every NR layer off at once; on again restores the layers that were on.
    Q_INVOKABLE bool setAllNrEnabled(bool enabled);
    bool nrAnyEnabled() const;
    // Node-mode positions are UI state and persist with the chain.
    Q_INVOKABLE bool setEffectPosition(int index, double x, double y);
    Q_INVOKABLE QVariantMap effectDescriptor(const QString& type) const;

    // Presets. A preset carries selected parts, so there is one preset concept,
    // not several.
    Q_INVOKABLE bool applyPresetIndex(int index);
    // Enhancement hotkeys. Each goes through the existing setter and its
    // validation, and confirms the result with a notice.
    Q_INVOKABLE bool cyclePreset(int step);      // +1 next, -1 previous, same edit mode, wraps
    Q_INVOKABLE bool cycleFgMultiplier();        // next of fgMultiplierChoices(), wraps
    // The fullscreen bar's multiplier segments: sets an offered multiplier while
    // frame generation is on, never switches it on (unlike the fgMultiplier setter).
    Q_INVOKABLE bool pickFgMultiplier(int multiplier);
    Q_INVOKABLE bool toggleFgHotkey();
    Q_INVOKABLE bool toggleSrHotkey();
    Q_INVOKABLE bool toggleNrHotkey();           // every NR layer, like the NR master switch
    Q_INVOKABLE bool toggleCompare();            // off <-> the last compare view (only original by default)
    bool textInputFocused() const;
    Q_INVOKABLE bool selectExportPreset(int index);
    Q_INVOKABLE bool savePresetAs(const QString& name, int contentsMask, bool nodeMode);
    Q_INVOKABLE bool deletePreset(int index);
    Q_INVOKABLE bool renamePreset(int index, const QString& name);
    Q_INVOKABLE bool duplicatePreset(int index);
    Q_INVOKABLE bool setDefaultPreset(int index);

    Q_INVOKABLE void refreshRecentFiles();
    Q_INVOKABLE void clearRecentFiles();
    Q_INVOKABLE QString formatTime(double seconds) const;

    // Diagnostics for the settings page: what the engine actually reports,
    // never a summary written by hand.
    Q_INVOKABLE QString diagnosticsReport() const;
    Q_INVOKABLE void openProjectPage();
    Q_INVOKABLE void copyDiagnostics();
    // Re-reads the runtime manifest (Settings → 组件与许可 calls it when shown).
    Q_INVOKABLE void refreshComponentList();

    void showFormatBadge(const engine::PlayerSnapshot& snapshot);


    bool doviFollow() const;
    void setDoviFollow(bool on);
    bool doviP7Compose() const;
    void setDoviP7Compose(bool on);
    bool doviFollowAverage() const;
    void setDoviFollowAverage(bool on);

signals:
    void mediaOpenRequested(); // Synchronous intent, before opening or waiting for success.
    void startupFullscreenRequested();

    void playlistRequested();
    void m3uStateChanged();
    void onlineStreamChanged();
    void onlineAuthChanged();
    void onlineToolsChanged();
    void nodeAnchorsChanged();
    void ps5Changed();
    void gamepadButtonMapChanged();
    void psnChanged();
    void ps5PairSaved();
    void ps5LoginPromptChanged();
    void ps5ControlChanged();
    void ps5GyroAimChanged();
    void xboxControlChanged();
    void moonlightUiChanged();
    void imageBatchChanged();
    void audioDevicesChanged();
    void subtitlesChanged();
    void subtitleTextChanged();
    void gameSubChanged();
    void gameSubHudLoadFailed(const QString& message);
    void preferencesChanged();
    void launchAtLoginChanged();
    void recordingChanged();
    void localCaptureControlChanged();
    void virtualCameraChanged();
    void replayChanged();
    void microphoneDevicesChanged();
    void colourLibraryChanged();
    // Emitted only when structural/media state changes (never 60 Hz frame ticks).
    void mediaStateChanged();
    void inputSignalChanged();
    // Emitted at ~4 Hz (or on seek/pause) for timeline position/progress/speed.
    void playbackTickChanged();
    // Emitted at ~4 Hz (or on state/revision change) for FPS, stage timings and counters.
    void telemetryChanged();
    // Legacy structural snapshot signal (emitted alongside mediaStateChanged).
    void snapshotChanged();
    void componentListChanged();
    void anrDownloadChanged();
    void rifeDownloadChanged();
    void perfChanged();
    void protectionDrawChanged();
    void presentationChanged();
    void compareChanged();
    void thumbnailGenerationChanged();
    void thumbnailSourceChanged(const QString& path);
    void settingsChanged();
    void fgChoicesChanged();
    void effectCapabilitiesChanged();
    void chainChanged();
    // A slider edits one group's values without touching the chain's structure,
    // labels or positions; only that group notifies (audit 2026-10-15 B1).
    void nrLayersChanged();
    void nrLabPreviewChanged();
    void videoHdrParamsChanged();
    void videoDenoiseChanged();
    void antiAliasChanged();
    void beautyChanged();
    void colourParamsChanged();
    void protectionChanged();
    void nrStabilizerChanged();
    void recentFilesChanged();
    void presetsChanged();
    void exportChanged();
    // Emitted when the capture device or screen-target lists are re-enumerated.
    void captureChanged();
    void uiDeviceGenerationChanged();
    void nvidiaDrsRestartPendingChanged();
    // User-facing notices the UI shows as a transient message: a rejected
    // chain edit, an export that finished, a failed open.
    void notice(const QString& text, bool isError);
    void textInputFocusChanged();
    void warningNotice(const QString& text);
    // A presentation-hooking overlay appeared in a run whose interface draws on the GPU
    // ("rtss": its OSD is kept out of this process; "nvidia": NVIDIA's in-game overlay and
    // "gamepp": GamePP, which cannot be kept out); a restart draws the interface in software.
    void overlayRestartSuggested(const QString& kind);
    // The UI moves to a page by name when a command implies it.
    void navigate(const QString& page);

private:
    // Whether smart SR can run with this RTX Video SR quality on the installed runtime.
    bool smartSrRunsWith(uint32_t quality) const;
    // Structural change: every chain-derived property notifies.
    void emitChainChanged();
    // Value edit of one group; a change of the chain's validity notifies everything.
    void emitParameterChanged(void (QmlPlayerBridge::*group)(), bool wasValid);
    void logShortcuts();
    // The recording settings both recorders follow, and the replay buffer
    // armed (or not) with them; its state for the interface.
    engine::RecordingSettings recordingOptions() const;
    bool screenshotBusy() const;
    CaptureControlResult dispatchLocalCaptureControl(CaptureControlAction action);
    QJsonObject localCaptureControlState() const;
    void syncReplay();
    void pollReplay();
    // DLAA anti-aliasing needs the DLSS SR runtime and adapter; false (with a notice) otherwise.
    bool dlaaAllowed();
    // 抖音直播伴侣 running (gfx/PresentationHooks.h): Realtime GPU priority is capped at
    // High while it runs and restored when it exits; 监控软件兼容 "off" leaves it alone.
    void updateGameSubGpuPriorityCap();
    void updateLiveCompanionCompat();
    // O1: applies the GPU priority cap for Douyin live companion and OBS together.
    void applyCoRunningCap();
    // The settings the UI is showing: the facade's pending copy, which the
    // engine has been asked to apply. Every settings property reads this, so
    // they can never disagree with each other.
    engine::EnhancementSettings settings() const;
    std::optional<ngx::NrWeightModel> nrLabModelAt(int index, int expectedModel) const;
    bool commitNrModelLab(const engine::NrModelLabSettings& lab, ngx::NrWeightModel model, bool undo = false, bool preview = false);
    bool restoreNrLabPreview(uint64_t* revision = nullptr);
    void startGpuSampler();
    void requestApplicationRestart(bool overlayCompatibility);
    void updateRunStatus();
    void syncAutoWindowsHdr(bool immediate = false);
    // vrrHint's text for a VRR level (the 重新检测 result notice uses it too).
    QString vrrHintText(int level) const;
    QString vrrSummaryText(int level) const;
    void applyPresentation();
    void applyAspect(bool force);
    void resumeSource(const QVariantMap& last, bool startupFullscreen);
    void openPath(const QString& path, bool startupFullscreen);
    void openDirectPath(const QString& path, bool startupFullscreen);
    bool openOnlineStreamUrl(const media::ClassifiedOnlineUrl& classified, bool startupFullscreen);
    void setupOnlineStream();
    void teardownOnlineStream();
    void stopOnlineStreamSession(bool keepStreamState = false, bool synchronous = false);
    void setOnlineFailure(const QString& message);
    void clearOnlineFailure();
    void tickOnlineStream();
    void syncDanmakuConfig();
    void queueResolvedSubtitles(const QStringList& localPaths);
    bool importM3uFileInternal(const QString& path, bool autoPlayFirst, bool startupFullscreen);
    bool importM3uUrlInternal(const QString& address, bool autoPlayFirst, bool fallbackDirectStream, bool startupFullscreen);
    void resumeCaptureSession(bool startupFullscreen);
    bool startCaptureSession(bool startupFullscreen);
    bool ps5Connect(bool startupFullscreen);
    bool acceptSourceRequest(bool startupFullscreen);
    void bindOpeningSession(bool startupFullscreen);
    // From Home, show the destination and connection note before opening the
    // live source so the video viewport has time to settle.
    void openAfterLivePage(const QString& pending, std::function<void()> open,
                           const QString& homeTarget = QStringLiteral("min"), bool startupFullscreen = false);
    bool rememberSource(const QString& kind, const QString& label, const QString& protectedAddress = {});
    // Edits either mask node in the active chain; rolls back when refused.
    void updateMaskOverlay();
    QVariantMap maskState(bool hud) const;
    bool editProtection(const std::function<bool(engine::ChainNode&)>& edit,bool hud=false);
    engine::ColorSettings selectedColourSettings() const;
    bool commitColour(const engine::ColorSettings& colour);
    // Reads the export job's snapshot and emits exportChanged.
    void pollExport();
    // Pushes a stored preference to whatever consumes it (subtitle overlay,
    // audio endpoint). Called after load and after every accepted change.
    void applyPreference(const QString& key);
    void applySavedGamepadButtonMap();
    bool commitGamepadButtonMap(const QVariantList& targets);
    // "自动" GPU priority: High in a window, Realtime in fullscreen (no-op for an explicit choice).
    void applyAutomaticGpuPriority();
    void syncNvidiaPowerProfileAsync();
    void scheduleEnhancementPrewarm();
    // Hold-to-compare key (press/release), handled for the whole application.
    bool eventFilter(QObject* watched, QEvent* event) override;
    void rememberPosition(bool flush);
    void refreshSubtitles(const std::wstring& media, const std::wstring& sidecarHint = {});
    void requestSubtitleScan(const std::wstring& path, const std::wstring& sidecarHint = {});
    void tickSubtitles();
    void drawSubtitleOverlay();
    void suspendGameSub();
    void tickImageBatch();
    void tickCapture();
    void tickPs5();
    void tickPs5Control(bool force = false);
    // restart: replace a running session (another pairing, or the user asked).
    void startPs5Control(bool restart);
    void stopPs5Control();
    bool captureCardLive() const;
    void tickMoonlight();
    void tickXbox();
    void tickPlaylist();
#ifdef VEYRA_ENABLE_XBOX
    void setupXbox();
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
    void setupMoonlight();
#endif
    void queryCapture(int kind, std::wstring device, bool startupFullscreen = false);
    QString fgRateNotice(int multiplier) const;
    // Opens a device/stream URI (capture, screen) the way openPath opens a file.
    void openSourceUri(const std::wstring& uri, const std::wstring& label, bool screenFill = false,
                       bool startupFullscreen = false);

    friend struct CaptureQueryBridgeTest;
    friend struct Ps5FormBridgeTest;
    friend struct RifeAvailabilityBridgeTest;
    friend struct EnhancementHotkeyBridgeTest;
    struct Impl;
    std::unique_ptr<Impl> impl_;
    QObject* nvidiaVrrProfile_ = nullptr;
    LiveTranslation* liveTranslation_ = nullptr;
    GameSubController* gameSub_ = nullptr;
    QObject* updates_ = nullptr;
    QObject* gameSubUpdates_ = nullptr;
    PerfDiagnostics* perfDiagnostics_ = nullptr;
    void createPerfDiagnostics();
};

} // namespace veyra::ui
