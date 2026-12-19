// QML bridge: Capture responsibilities.
#include "../QmlPlayerBridge_p.h"
#include "veyra/source/WasapiAudioInput.h"
#include "veyra/source/CaptureAutoAdapt.h"
#include "VirtualCaptureAudioSetup.h"
#include <QGuiApplication>
#include <QWindow>
#include <algorithm>
#include <cmath>
#include <format>
#include <dxgi1_6.h>
#include <limits>
#include <utility>
#include <wrl/client.h>
#include <map>

namespace veyra::ui {
// --- capture dialog ----------------------------------------------------------
// Menu action only. The matched endpoint is stored using the normal capture settings.
constexpr int kMatchElgatoAudio = std::numeric_limits<int>::min();
static QString captureProbeExe() {
    return QCoreApplication::applicationDirPath() + QStringLiteral("/veyra_qml_ui.exe");
}
namespace {
struct SurroundProbeKey {
    std::wstring path;
    bool audio = false;
    bool operator<(const SurroundProbeKey& other) const {
        return audio != other.audio ? audio < other.audio : path < other.path;
    }
};
struct SurroundProbeCache {
    std::mutex mutex;
    uint64_t generation = 0;
    std::map<SurroundProbeKey, unsigned> ready;
    std::set<SurroundProbeKey> pending;
    std::atomic<uint64_t> updates{0};
};
// Immortal cache because detached DirectShow probe threads may outlive UI teardown.
SurroundProbeCache& surroundProbeCache() {
    static auto* cache = new SurroundProbeCache();
    return *cache;
}
std::map<const void*, uint64_t>& surroundPolledUpdates() {
    static auto* polled = new std::map<const void*, uint64_t>();
    return *polled;
}
void invalidateSurroundProbeCache() {
    auto& cache = surroundProbeCache();
    std::lock_guard lock(cache.mutex);
    ++cache.generation;
    cache.ready.clear();
    cache.pending.clear();
}
std::optional<SurroundProbeKey> selectedSurroundProbeTarget(
    bool audioMissing,
    int audioChoice,
    const std::wstring& captureDevice,
    std::vector<source::CaptureDevice>& captureVideo,
    std::vector<source::CaptureDevice>& captureAudio,
    source::CaptureDevice*& device) {
    device = nullptr;
    if (audioMissing) return std::nullopt;
    if (audioChoice == source::kCaptureAudioFromVideoDevice) {
        for (auto& d : captureVideo) {
            if (d.path != captureDevice) continue;
            if (!d.path.empty() && !source::decklink::isPath(d.path) && d.hasEmbeddedAudio) {
                device = &d;
                return SurroundProbeKey{d.path, false};
            }
            return std::nullopt;
        }
        return std::nullopt;
    }
    if (audioChoice >= 0 && size_t(audioChoice) < captureAudio.size()) {
        auto& d = captureAudio[size_t(audioChoice)];
        if (!d.wasapi && !d.virtualSpeaker && !d.path.empty()) {
            device = &d;
            return SurroundProbeKey{d.path, true};
        }
    }
    return std::nullopt;
}
bool syncSelectedSurroundLayouts(
    bool audioMissing,
    int audioChoice,
    const std::wstring& captureDevice,
    std::vector<source::CaptureDevice>& captureVideo,
    std::vector<source::CaptureDevice>& captureAudio,
    bool startProbe) {
    source::CaptureDevice* device = nullptr;
    const auto target = selectedSurroundProbeTarget(audioMissing, audioChoice, captureDevice, captureVideo, captureAudio, device);
    if (!target || !device) return false;
    auto& cache = surroundProbeCache();
    uint64_t gen = 0;
    {
        std::lock_guard lock(cache.mutex);
        if (const auto it = cache.ready.find(*target); it != cache.ready.end()) {
            if (device->pcmSurroundLayouts != it->second) {
                device->pcmSurroundLayouts = it->second;
                return true;
            }
            return false;
        }
        if (!startProbe || cache.pending.contains(*target)) return false;
        cache.pending.insert(*target);
        gen = cache.generation;
    }
    SurroundProbeKey key = *target;
    try {
        std::thread([key = std::move(key), gen, exe = captureProbeExe()] {
            const auto reply = runCaptureProbe(exe, key.audio ? probeSeparateAudio : probeEmbeddedAudio, key.path);
            const auto mask = reply.surroundMask;
            if (FAILED(reply.info.code))
                log::warn("capture-query", std::format("surround failed hr=0x{:08X}", uint32_t(reply.info.code)));
            auto& c = surroundProbeCache();
            std::lock_guard lock(c.mutex);
            if (c.generation == gen) {
                c.pending.erase(key);
                c.ready[key] = mask;
                c.updates.fetch_add(1, std::memory_order_release);
            }
        }).detach();
    } catch (const std::system_error& error) {
        std::lock_guard lock(cache.mutex);
        if (cache.generation == gen) cache.pending.erase(*target);
        log::error("capture-query", error.what());
    }
    return false;
}
} // namespace
static QString captureDeviceUiLabel(const source::CaptureDevice& device) {
    return source::decklink::isPath(device.path)
        ? uiText(device.name).replace(QStringLiteral("跟随驱动输入"), uiText(L"跟随驱动输入")) : utf8Of(device.name);
}
QVariantList QmlPlayerBridge::captureDevices() const {
    // The source's own enumeration (asynchronous, see refreshCaptureDevices). An
    // empty list means the machine reports no capture devices.
    QVariantList out;
    for (const auto& d : impl_->captureVideo) {
        const bool native=source::decklink::isPath(d.path);
        const bool enabled=impl_->prefBool("blackmagicNativeCapture",false);
        if(native&&!enabled)continue;
        if(!native&&enabled&&source::isBlackmagicCaptureDevice(d.name,d.path))continue;
        // Hardware has a kernel DevicePath (\\?\usb#..., \\?\pci#...); virtual cameras (OBS, Veyra's own,
        // live-streaming tools) only have a software moniker. 一键适配 picks among real cards.
        const bool virtualCamera = !native && !(d.path.size() > 4 && d.path.compare(0, 4, L"\\\\?\\") == 0);
        out << QVariantMap{{"id", utf8Of(d.path)}, {"label", captureDeviceUiLabel(d)}, {"embeddedAudio", d.hasEmbeddedAudio},
                           {"virtual", virtualCamera}};
    }
    return out;
}
QString QmlPlayerBridge::captureDeviceId() const { return utf8Of(impl_->captureDevice); }
void QmlPlayerBridge::setCaptureDeviceId(const QString& value) {
    if (impl_->captureDriverSettingsOpen || (impl_->captureBusy && impl_->captureQueryKind == 5)) return;
    if (impl_->captureDevice == wideOf(value)) return;
    impl_->captureDevice = wideOf(value);
    impl_->captureFormatList.clear();++impl_->captureFormatGeneration;
    impl_->captureResolutionChoice.clear();impl_->captureRateChoice.clear();
    impl_->captureRequestedResolution.clear();
    impl_->captureFormatKey=impl_->captureDevice==impl_->capturePrefs.videoPath?impl_->capturePrefs.formatKey:std::wstring{};
    impl_->captureDriverFormatKey.clear();
    // Keep the saved choice, including explicitly disabled audio.
    impl_->captureColor = impl_->capturePrefs.colorForDevice(impl_->captureDevice);
    if(impl_->captureDevice==impl_->capturePrefs.videoPath)impl_->restoreCaptureForm();
    else {
        const auto audio = source::CaptureCardSource::recommendCaptureAudio(
            impl_->captureDevice, impl_->captureVideo, impl_->captureAudio);
        impl_->captureAudioChoice = audio.value_or(source::kCaptureAudioDisabled);
        impl_->captureAudioChannels = 0;
        impl_->captureAudioMissing = false;
        if (audio) {
            const bool isWasapi = *audio >= 0 && size_t(*audio) < impl_->captureAudio.size() && impl_->captureAudio[size_t(*audio)].wasapi;
            log::info("capture-ui", std::format("selected matching capture audio index={} wasapi={}", *audio, isWasapi ? 1 : 0));
        }
    }
    if(!impl_->persistCaptureSelection())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    syncSelectedSurroundLayouts(impl_->captureAudioMissing, impl_->captureAudioChoice, impl_->captureDevice, impl_->captureVideo, impl_->captureAudio, true);
    if (!impl_->captureDevice.empty()) queryCapture(1, impl_->captureDevice);
    emit captureChanged();
}
QString QmlPlayerBridge::captureDeviceLabel() const {
    for (const auto& d : impl_->captureVideo) if (d.path == impl_->captureDevice) return captureDeviceUiLabel(d);
    return impl_->captureDevice.empty() ? tr("未选择设备") : tr("设备未连接");
}
static QString captureFormatUiLabel(const source::CaptureFormat& f, const std::wstring& device) {
    auto label=uiText(f.label);
    if(source::decklink::isPath(device))label=label.replace(QStringLiteral("逐行"),QmlPlayerBridge::tr("逐行")).replace(QStringLiteral("隔行"),QmlPlayerBridge::tr("隔行"));
    if(source::captureMjpegFormat(f))label+=uiText(L"（不建议使用）");
    return label;
}
QVariantList QmlPlayerBridge::captureFormats() const {
    return impl_->captureList(impl_->captureFormatsCache, impl_->captureDevice, {}, [this] {
        QVariantList out;
        out.reserve(qsizetype(impl_->captureFormatList.size()));
        for (const auto& f : impl_->captureFormatList) {
            out << QVariantMap{{"id", utf8Of(f.key)}, {"label", captureFormatUiLabel(f, impl_->captureDevice)}, {"tier", f.tier},
                               {"costHint", source::captureFormatNeedsCostHint(static_cast<source::CaptureFormatTier>(f.tier))}, {"driverCurrent", f.driverCurrent},
                               {"width", int(f.width)}, {"height", int(f.height)}, {"fps", f.fps}, {"pixel", uiText(f.pixel)},
                               {"scan", uiText(f.scan)}, {"interlaced", f.interlaced}, {"disabled", !f.supported}, {"rangeCandidate", f.rangeCandidate}, {"danger",source::captureMjpegFormat(f)}};
        }
        return out;
    });
}
QString QmlPlayerBridge::captureFormatKey() const { return utf8Of(impl_->captureFormatKey); }
QString QmlPlayerBridge::captureFormatLabel() const {
    if (impl_->captureFormatKey.empty()) return {};
    for (const auto& f : impl_->captureFormatList)
        if (f.key == impl_->captureFormatKey) return captureFormatUiLabel(f, impl_->captureDevice);
    return {};
}
bool QmlPlayerBridge::captureFormatCostHint() const {
    if (impl_->captureFormatKey.empty()) return false;
    for (const auto& f : impl_->captureFormatList)
        if (f.key == impl_->captureFormatKey) return source::captureFormatNeedsCostHint(static_cast<source::CaptureFormatTier>(f.tier));
    return false;
}
bool QmlPlayerBridge::captureMjpegSelected() const {
    const auto* format=source::selectCaptureFormat(impl_->captureFormatList,-1,impl_->captureFormatKey);
    return format&&source::captureMjpegFormat(*format);
}
void QmlPlayerBridge::setCaptureFormatKey(const QString& key) {
    const auto* format=source::selectCaptureFormat(impl_->captureFormatList,-1,wideOf(key));
    if(!format){
        // Retain the attempted identity as invalid, so a subsequent Connect
        // cannot silently open the previous selection instead.
        impl_->captureFormatKey=wideOf(key);
        impl_->captureStatus=tr("此采集卡无此格式，请重新选择分辨率、帧率和像素格式。");
        emit notice(impl_->captureStatus,true);emit captureChanged();return;
    }
    if (impl_->captureFormatKey == format->key && impl_->captureResolutionChoice == source::captureResolutionId(*format) && impl_->captureRateChoice == source::captureFrameRateGroupId(*format)) return;
    impl_->captureResolutionChoice=source::captureResolutionId(*format);
    impl_->captureRateChoice=source::captureFrameRateGroupId(*format);
    impl_->captureFormatKey = format->key;
    impl_->captureStatus.clear();
    if(!impl_->persistCaptureSelection(true))emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    emit captureChanged();
}
namespace {
QVariantList captureChoiceList(const std::vector<source::CaptureFormatOption>& options) {
    QVariantList out;
    for (const auto& option : options)
        out << QVariantMap{{"id", utf8Of(option.id)}, {"label", uiText(option.label)+(option.discouraged?uiText(L"（不建议使用）"):QString{})}, {"disabled",option.disabled},{"danger",option.discouraged}};
    return out;
}
const source::CaptureFormat* selectedCaptureFormat(const std::vector<source::CaptureFormat>& formats, const std::wstring& key) {
    return source::selectCaptureFormat(formats, -1, key);
}
}
QVariantList QmlPlayerBridge::captureResolutionOptions() const {
    return impl_->captureList(impl_->captureResolutionCache, {}, {}, [this] { return captureChoiceList(source::captureResolutionOptions(impl_->captureFormatList)); });
}
QString QmlPlayerBridge::captureResolutionId() const {
    return utf8Of(impl_->captureResolutionChoice);
}
void QmlPlayerBridge::setCaptureResolutionId(const QString& id) {
    QString normalized=id.trimmed().toLower();normalized.remove(QLatin1Char(' '));
    normalized.replace(QChar(0x00D7),QLatin1Char('x'));
    const auto wide = wideOf(normalized);
    if(impl_->captureResolutionChoice==wide)return;
    const auto* sample=source::captureResolutionSample(impl_->captureFormatList,wide);
    if(!sample){
        const auto hint=source::captureResolutionHint(wide);
        if(hint.width&&hint.height&&!impl_->captureDevice.empty()&&!source::decklink::isPath(impl_->captureDevice)){
            impl_->captureRequestedResolution=wide;queryCapture(4,impl_->captureDevice);return;
        }
        emit notice(tr("此采集卡无此格式，请重新选择分辨率、帧率和像素格式。"),true);return;
    }
    impl_->captureResolutionChoice=wide;
    if(!source::captureRateSample(impl_->captureFormatList,wide,impl_->captureRateChoice))
        if(const auto* rate=source::captureDefaultFrameRate(impl_->captureFormatList,wide))impl_->captureRateChoice=source::captureFrameRateGroupId(*rate);
    impl_->captureFormatKey.clear();
    if(!impl_->persistCaptureSelection(true))emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    emit captureChanged();
}
QVariantList QmlPlayerBridge::captureFrameRateOptions() const {
    // Common rates only unless 显示全部可用帧率 is on (captureVisibleFrameRates).
    const bool all = impl_->prefBool("captureShowAllFrameRates", false);
    return impl_->captureList(impl_->captureRateCache, impl_->captureResolutionChoice, impl_->captureRateChoice + (all ? L"|all" : L""), [this, all] {
        size_t hidden = 0;
        const auto rates = source::captureVisibleFrameRates(source::captureFrameRateOptions(impl_->captureFormatList,
            source::captureResolutionSample(impl_->captureFormatList, impl_->captureResolutionChoice)), impl_->captureRateChoice, all, &hidden);
        impl_->captureHiddenRates = int(hidden);
        return captureChoiceList(rates);
    });
}
int QmlPlayerBridge::captureHiddenFrameRates() const {
    (void)captureFrameRateOptions();   // the count is built with the list
    return impl_->captureHiddenRates;
}
QString QmlPlayerBridge::captureFrameRateId() const {
    return utf8Of(impl_->captureRateChoice);
}
void QmlPlayerBridge::setCaptureFrameRateId(const QString& id) {
    const auto wide = wideOf(id);
    if(impl_->captureResolutionChoice.empty()){emit notice(tr("请先选择分辨率"),true);return;}
    if(impl_->captureRateChoice==wide)return;
    if(!source::captureRateSample(impl_->captureFormatList,impl_->captureResolutionChoice,wide)){
        emit notice(tr("此采集卡无此格式，请重新选择分辨率、帧率和像素格式。"),true);return;
    }
    const auto* sample=source::captureRateSample(impl_->captureFormatList,impl_->captureResolutionChoice,wide);
    impl_->captureRateChoice=source::captureFrameRateGroupId(*sample);impl_->captureFormatKey.clear();
    if(!impl_->persistCaptureSelection(true))emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    emit captureChanged();
}
QVariantList QmlPlayerBridge::capturePixelOptions() const {
    return impl_->captureList(impl_->capturePixelCache, impl_->captureResolutionChoice, impl_->captureRateChoice, [this] {
        return captureChoiceList(source::capturePixelOptions(impl_->captureFormatList, source::captureRateSample(impl_->captureFormatList,impl_->captureResolutionChoice,impl_->captureRateChoice)));
    });
}
bool QmlPlayerBridge::captureMjpegEligible() const {
    const auto& i = *impl_;
    const auto* f = source::selectCapturePixelFormat(i.captureFormatList, i.captureResolutionChoice,
                                                     i.captureRateChoice, i.captureFormatKey);
    return f && source::captureMjpegDecoderAvailable(*f);
}
bool QmlPlayerBridge::captureMjpegCudaBuilt() const {
    return source::CaptureCardSource::cudaMjpegBuilt();
}
int QmlPlayerBridge::captureMjpegDecoder() const {
    const int mode = impl_->prefInt("captureMjpegDecoder", 0);
    if (mode == 2 && !captureMjpegCudaBuilt()) return 1;
    return mode >= 0 && mode <= 2 ? mode : 0;
}
void QmlPlayerBridge::setCaptureMjpegDecoder(int mode) {
    if (mode < 0 || mode > 2 || (mode == 2 && !captureMjpegCudaBuilt())) return;
    impl_->prefs["captureMjpegDecoder"] = mode;
    if (!impl_->savePrefs()) emit notice(tr("采集设置保存失败，请检查配置目录是否可写"), true);
    emit preferencesChanged();
    emit captureChanged();
}
QString QmlPlayerBridge::capturePixelId() const {
    const auto* format = source::selectCapturePixelFormat(impl_->captureFormatList,impl_->captureResolutionChoice,impl_->captureRateChoice,impl_->captureFormatKey);
    return format ? utf8Of(format->key) : QString();
}
void QmlPlayerBridge::setCapturePixelId(const QString& id) {
    const auto key = wideOf(id);
    if(impl_->captureResolutionChoice.empty()){emit notice(tr("请先选择分辨率"),true);return;}
    if(!source::selectCapturePixelFormat(impl_->captureFormatList,impl_->captureResolutionChoice,impl_->captureRateChoice,key)){
        impl_->captureFormatKey=key;
        impl_->captureStatus=tr("此采集卡无此格式，请重新选择分辨率、帧率和像素格式。");
        emit notice(impl_->captureStatus,true);emit captureChanged();return;
    }
    setCaptureFormatKey(id);
}
QVariantList QmlPlayerBridge::captureAudioInputs() const {
    QVariantList out{QVariantMap{{"id", source::kCaptureAudioDisabled}, {"label", tr("不采集音频")}}};
    if(impl_->captureAudioMissing)out<<QVariantMap{{"id",-4},{"label",tr("上次的音频输入未连接")},{"disabled",true}};
    if (const auto audio = source::CaptureCardSource::recommendCaptureAudio(
            impl_->captureDevice, impl_->captureVideo, impl_->captureAudio)) {
        const auto target = *audio < 0 ? tr("视频设备内置音频（已检测）")
            : QStringLiteral("[%1] %2").arg(
                impl_->captureAudio[size_t(*audio)].wasapi ? QStringLiteral("WASAPI") : QStringLiteral("DirectShow"),
                utf8Of(impl_->captureAudio[size_t(*audio)].name));
        out << QVariantMap{{"id", kMatchElgatoAudio}, {"label", tr("自动") + QStringLiteral(" · ") + target}};
    }
    for (const auto& d : impl_->captureVideo) {
        if (d.path != impl_->captureDevice) continue;
        out << QVariantMap{{"id", source::kCaptureAudioFromVideoDevice},
                           {"label", d.hasEmbeddedAudio ? tr("视频设备内置音频（已检测）") : tr("尝试视频设备内置音频")}};
        if (source::isGc573CaptureDevice(d.path))
            out << QVariantMap{{"id", source::kCaptureAudioGc573Lpcm}, {"label", QStringLiteral("GC573 HDMI LPCM 7.1")}, {"pcmOnly", true}};
    }
    for (size_t i = 0; i < impl_->captureAudio.size(); ++i) {
        const auto& device = impl_->captureAudio[i];
        const auto label = device.virtualSpeaker ? tr("Veyra 虚拟扬声器 · %1").arg(utf8Of(device.name))
            : QStringLiteral("[%1] %2").arg(device.wasapi ? QStringLiteral("WASAPI") : QStringLiteral("DirectShow"), utf8Of(device.name));
        out << QVariantMap{{"id", int(i)}, {"label", label}};
    }
    return out;
}
QString QmlPlayerBridge::captureAudioInputStatus() const {
    const auto& audio = impl_->snapshot.captureAudio;
    if (!audio.error.empty()) return uiText(audio.error);
    if (!audio.inputChannels) return {};
    const auto channels = tr("%1 声道").arg(audio.inputChannels);
    const auto format = audio.inputBitstream.empty() ? QStringLiteral("PCM") : utf8Of(audio.inputBitstream);
    return format + QStringLiteral(" · ") + channels;
}
int QmlPlayerBridge::captureAudioChoice() const { return impl_->captureAudioMissing?-4:impl_->captureAudioChoice; }
void QmlPlayerBridge::setCaptureAudioChoice(int choice) {
    const bool matchedAuto = choice == kMatchElgatoAudio;
    if (matchedAuto) {
        const auto audio = source::CaptureCardSource::recommendCaptureAudio(
            impl_->captureDevice, impl_->captureVideo, impl_->captureAudio);
        if (!audio) return;
        choice = *audio;
    }
    if (choice == source::kCaptureAudioGc573Lpcm) {
        if (!source::isGc573CaptureDevice(impl_->captureDevice)) return;
    } else if (choice < source::kCaptureAudioFromVideoDevice || choice >= int(impl_->captureAudio.size())) return;
    if (matchedAuto || choice != impl_->captureAudioChoice || impl_->captureAudioMissing) impl_->captureAudioChannels = 0;
    impl_->captureAudioChoice = choice;
    impl_->captureAudioMissing=false;
    // Remember the audio choice for this device as soon as it is picked, not only on
    // 连接并开始 (field report 2026-10-01: picked, closed, and it was gone next time).
    if(!impl_->persistCaptureSelection())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    syncSelectedSurroundLayouts(impl_->captureAudioMissing, impl_->captureAudioChoice, impl_->captureDevice, impl_->captureVideo, impl_->captureAudio, true);
    emit captureChanged();
}
QVariantList QmlPlayerBridge::captureAudioLayouts() const {
    const auto& i = *impl_;
    if (i.captureAudioMissing) return {};
    unsigned layouts = 0;
    if (i.captureAudioChoice == source::kCaptureAudioFromVideoDevice) {
        for (const auto& d : i.captureVideo)
            if (d.path == i.captureDevice) { layouts = d.pcmSurroundLayouts; break; }
    } else if (i.captureAudioChoice >= 0 && size_t(i.captureAudioChoice) < i.captureAudio.size()) {
        layouts = i.captureAudio[size_t(i.captureAudioChoice)].pcmSurroundLayouts;
    }
    if (!layouts && !i.captureAudioChannels) return {};
    QVariantList options{QVariantMap{{"id", QStringLiteral("0")}, {"label", tr("自动")}}};
    for (const unsigned channels : {6u, 8u}) {
        const bool available = (layouts & (1u << channels)) != 0;
        if (available || channels == i.captureAudioChannels)
            options << QVariantMap{{"id", QString::number(channels)},
                                   {"label", channels == 6 ? QStringLiteral("5.1 PCM") : QStringLiteral("7.1 PCM")},
                                   {"disabled", !available}};
    }
    return options;
}
int QmlPlayerBridge::captureAudioChannels() const { return int(impl_->captureAudioChannels); }
void QmlPlayerBridge::setCaptureAudioChannels(int channels) {
    if (!source::validCaptureAudioChannels(unsigned(channels)) || channels == captureAudioChannels()) return;
    if (channels && !std::ranges::any_of(captureAudioLayouts(), [channels](const QVariant& value) {
        const auto option = value.toMap();
        return option.value("id").toInt() == channels && !option.value("disabled").toBool();
    })) return;
    impl_->captureAudioChannels = unsigned(channels);
    if (!impl_->persistCaptureSelection()) emit notice(tr("采集设置保存失败，请检查配置目录是否可写"), true);
    emit captureChanged();
}
int QmlPlayerBridge::captureColorSpace() const { return int(source::captureColorSpace(impl_->captureColor)); }
void QmlPlayerBridge::setCaptureColorSpace(int value) {
    if (value < 0 || value > 3) return;
    impl_->captureColor = source::captureColorOverride(unsigned(value), source::captureColorRange(impl_->captureColor));
    if(!impl_->persistCaptureSelection())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    emit captureChanged();
}
int QmlPlayerBridge::captureColorRange() const { return int(source::captureColorRange(impl_->captureColor)); }
void QmlPlayerBridge::setCaptureColorRange(int value) {
    if (value < 0 || value > 2) return;
    impl_->captureColor = source::captureColorOverride(source::captureColorSpace(impl_->captureColor), unsigned(value));
    if(!impl_->persistCaptureSelection())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    emit captureChanged();
}
double QmlPlayerBridge::captureRequestedFps() const { return impl_->captureFps; }
void QmlPlayerBridge::setCaptureRequestedFps(double value) {
    if (!source::validCaptureFrameRate(value)) { emit notice(tr("采集帧率请输入 1–1000 的数字（可带小数），或 0 沿用设备默认"), true); return; }
    if (impl_->captureFps == value) return;
    impl_->captureFps = value;
    // Saved as soon as it is typed, as the audio choice is (field report 2026-10-01: the
    // new rate was lost unless another option was changed before closing).
    if(!impl_->persistCaptureSelection())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    veyra::log::info("capture-ui", std::format("requested fps={}", value));
    emit captureChanged();
}
int QmlPlayerBridge::captureAudioIngress() const { return int(settings().captureAudio); }
void QmlPlayerBridge::setCaptureAudioIngress(int value) {
    if (value < 0 || value > 2) return;
    auto s = settings(); s.captureAudio = static_cast<engine::CaptureAudioIngress>(value);
    if(impl_->commit(std::move(s))){impl_->prefs["captureAudioIngress"]=value;if(!impl_->savePrefs())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);}
    emit settingsChanged();
}
int QmlPlayerBridge::captureBufferMode() const { return int(settings().captureBuffer); }
void QmlPlayerBridge::setCaptureBufferMode(int value) {
    if (value < 0 || value > 2) return;
    auto s = settings(); s.captureBuffer = static_cast<source::CaptureBufferMode>(value);
    if(impl_->commit(std::move(s))){impl_->prefs["captureBufferMode"]=value;if(!impl_->savePrefs())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);}
    emit settingsChanged();
}
bool QmlPlayerBridge::captureQueryBusy() const { return impl_->captureBusy || impl_->captureDriverSettingsOpen; }
bool QmlPlayerBridge::captureQueryTimedOut() const { return impl_->captureQueryTimedOut; }
QString QmlPlayerBridge::captureStatus() const { return impl_->captureStatus; }
bool QmlPlayerBridge::captureBlackmagicDevice() const {
    for (const auto& d : impl_->captureVideo) if (d.path == impl_->captureDevice) return source::decklink::isPath(d.path)||source::isBlackmagicCaptureDevice(d.name, d.path);
    return false;
}
bool QmlPlayerBridge::openCaptureDriverSettings(bool inputSelector) {
    auto& i = *impl_;
    if (captureQueryBusy() || i.captureDevice.empty()) { emit notice(tr("请先选择设备并等待查询完成"), true); return false; }
    if (i.openingSource || (i.snapshot.capture && !i.engine.idle())) { emit notice(tr("请等待连接结束并断开采集，再打开驱动设置"), true); return false; }
    HWND owner = i.videoWindow ? GetAncestor(i.videoWindow, GA_ROOT) : nullptr;
    if (!owner) if (auto* window = QGuiApplication::focusWindow()) owner = reinterpret_cast<HWND>(window->winId());
    i.captureDriverSettingsOpen = true; emit captureChanged();
    std::wstring error;
    const bool ok = source::CaptureCardSource::showDeviceProperties(i.captureDevice, reinterpret_cast<uintptr_t>(owner), inputSelector, error, &i.captureDriverFormatKey);
    i.captureDriverSettingsOpen = false;
    if (!ok) { i.captureStatus = uiText(error); emit notice(i.captureStatus, true); emit captureChanged(); return false; }
    // Some property pages change only this filter instance's IAMStreamConfig.
    // Carry its exact identity to the new graph instead of discarding it.
    queryCapture(3, i.captureDevice);
    return true;
}
bool QmlPlayerBridge::captureMagewellDevice() const { return source::magewell::isProCaptureDevicePath(impl_->captureDevice); }
QString QmlPlayerBridge::captureMagewellStatus() const {
    std::wstring runtime;
    if (!source::magewell::runtimeAvailable(&runtime))
        return tr("找不到美乐威运行库 LibMWCapture.dll（应在软件的 runtime\\magewell 文件夹里，或装美乐威驱动/SDK）");
    return veyra::ui::i18n::text(source::magewell::statusText());
}
bool QmlPlayerBridge::captureVirtualAudioInstalled() const { return impl_->captureVirtualAudioInstalled; }
static bool captureVirtualAudioRemovalBlockedBy(const engine::PlayerSnapshot& snapshot) {
    return snapshot.transport == engine::TransportState::Opening ||
           snapshot.transport == engine::TransportState::Stopping ||
           (snapshot.capture && snapshot.running);
}
bool QmlPlayerBridge::captureVirtualAudioRemovalBlocked() const {
    return impl_->openingSource || captureVirtualAudioRemovalBlockedBy(impl_->snapshot);
}
bool QmlPlayerBridge::captureVirtualAudioBusy() const {
    return impl_->captureVirtualAudioSetup && impl_->captureVirtualAudioSetup->busy();
}
void QmlPlayerBridge::setupCaptureVirtualAudio(bool uninstall) {
    if (captureVirtualAudioBusy()) return;
    if (uninstall && (impl_->openingSource || captureVirtualAudioRemovalBlockedBy(impl_->engine.snapshot()))) {
        emit notice(tr("请先断开采集并等待连接结束"), true);
        return;
    }
    auto& i = *impl_;
    i.captureVirtualAudioInstalled = !source::WasapiAudioInput::devices(true,true).empty();
    emit captureChanged();
    if (i.captureVirtualAudioInstalled != uninstall) {
        emit notice(uninstall ? tr("未检测到已安装的 VB-CABLE") : tr("已检测到 VB-CABLE，无需重复安装"), false);
        refreshCaptureDevices();
        return;
    }
    if (!i.captureVirtualAudioSetup) {
        i.captureVirtualAudioSetup = new VirtualCaptureAudioSetup(this);
        connect(i.captureVirtualAudioSetup, &VirtualCaptureAudioSetup::busyChanged, this, &QmlPlayerBridge::captureChanged);
        connect(i.captureVirtualAudioSetup, &VirtualCaptureAudioSetup::completed, this,
            [this](const QString& message, bool warning) {
                emit notice(message, warning);
                refreshCaptureDevices();
            });
    }
    i.captureVirtualAudioSetup->start(dataDirectory());
}
void QmlPlayerBridge::openCaptureWindowsListen() {
    if (!VirtualCaptureAudioSetup::openRecordingSettings())
        emit notice(tr("无法打开 Windows 录制设备，请在声音控制面板打开“录制”"), true);
}
void QmlPlayerBridge::openCaptureVirtualAudioVendor() {
    if (!QDesktopServices::openUrl(QUrl(QStringLiteral("https://vb-audio.com/Cable/"))))
        emit notice(tr("无法打开 VB-Audio 官网"), true);
}

QVariantList QmlPlayerBridge::captureProfiles() const {
    QVariantList choices;
    const auto profiles = impl_->prefs.value("captureProfiles").toMap();
    for (auto it = profiles.cbegin(); it != profiles.cend(); ++it)
        choices << QVariantMap{{"id", it.key()}, {"label", it.key()}};
    return choices;
}

bool QmlPlayerBridge::saveCaptureProfile(const QString& input) {
    auto& i = *impl_;
    const QString name = input.trimmed();
    const auto* format = source::selectCapturePixelFormat(i.captureFormatList, i.captureResolutionChoice,
                                                         i.captureRateChoice, i.captureFormatKey);
    if (captureQueryBusy() || name.isEmpty() || name.size() > 64 || i.captureDevice.empty() ||
        !format || !format->supported || i.captureAudioMissing) {
        emit notice(tr("请先选择采集设备和格式"), true);
        return false;
    }
    if (!i.persistCaptureSelection()) {
        emit notice(tr("采集设置保存失败，请检查配置目录是否可写"), true);
        return false;
    }
    const auto& c = i.capturePrefs;
    auto profiles = i.prefs.value("captureProfiles").toMap();
    // Store stable identities, never DirectShow ordinals or translated labels.
    QVariantMap profile{
        {"video", utf8Of(c.videoPath)}, {"format", utf8Of(c.formatKey)},
        {"audio", utf8Of(c.audioPath)}, {"mode", c.audioMode}, {"channels", c.audioChannels},
        {"color", c.colorOverride}, {"fps", c.requestedFps}, {"captureAudioIngress", captureAudioIngress()},
        {"captureBufferMode", captureBufferMode()}, {"captureForceSdr", captureForceSdr()},
        {"captureFlipVertical", captureFlipVertical()}, {"captureAudioMonitor", i.prefBool("captureAudioMonitor", true)},
        {"blackmagicNativeCapture", i.prefBool("blackmagicNativeCapture", false)},
        {"magewellLowLatency", i.prefBool("magewellLowLatency", false)}};
    if (source::captureMjpegDecoderAvailable(*format))
        profile["captureMjpegDecoder"] = captureMjpegDecoder();
    profiles[name] = profile;
    if (!i.writeCaptureProfiles(profiles)) {
        emit notice(tr("采集设置保存失败，请检查配置目录是否可写"), true);
        return false;
    }
    emit preferencesChanged();
    emit notice(tr("已保存采集配置「%1」").arg(name), false);
    return true;
}

bool QmlPlayerBridge::removeCaptureProfile(const QString& name) {
    auto profiles = impl_->prefs.value("captureProfiles").toMap();
    if (captureQueryBusy() || !profiles.remove(name)) return false;
    if (!impl_->writeCaptureProfiles(profiles)) {
        emit notice(tr("采集设置保存失败，请检查配置目录是否可写"), true);
        return false;
    }
    emit preferencesChanged();
    return true;
}

bool QmlPlayerBridge::loadCaptureProfile(const QString& name) {
    auto& i = *impl_;
    if (captureQueryBusy() || i.captureDriverSettingsOpen) return false;
    const auto p = i.prefs.value("captureProfiles").toMap().value(name).toMap();
    const auto path = wideOf(p.value("video").toString());
    if (path.empty() || p.value("format").toString().isEmpty()) return false;
    i.loadingCaptureProfile = name;
    queryCapture(5, path);
    return i.captureBusy;
}

void QmlPlayerBridge::refreshCaptureDevices() {
    if (impl_->captureDriverSettingsOpen) return;
    // Opening the picker and its host can request the same enumeration in
    // one event turn. Keep the in-flight result instead of probing twice.
    if (impl_->captureBusy && impl_->captureQueryKind == 0 && !impl_->captureQueryTimedOut &&
        !impl_->captureNextQuery) return;
    invalidateSurroundProbeCache();
    impl_->capturePrefs = ui::CapturePreferenceStore(impl_->dataDir).load();
    queryCapture(0, {});
}
void QmlPlayerBridge::queryCapture(int kind, std::wstring device, bool startupFullscreen) {
    auto& i = *impl_;
    if (captureQueryBusy()) { i.captureNextQuery=Impl::CaptureQueryRequest{kind,std::move(device),startupFullscreen};return; }
    i.captureBusy = true; i.captureQueryKind = kind;
    i.captureQueryTimedOut = false;
    i.captureQueryStarted = std::chrono::steady_clock::now();
    i.captureStatus = kind == 0 ? tr("正在查询采集设备…当前播放继续") : tr("正在读取设备支持的格式…");
    const auto preferred=kind==5 ? wideOf(i.prefs.value("captureProfiles").toMap()
                                        .value(i.loadingCaptureProfile).toMap().value("format").toString()) :
        kind==2?i.capturePrefs.formatKey:
        kind==3&&!i.captureDriverFormatKey.empty()?i.captureDriverFormatKey:i.captureFormatKey;
    const auto requested=kind==4?i.captureRequestedResolution:
        preferred.empty()&&wideOf(i.prefs.value("captureDraftDevice").toString())==device?
            wideOf(i.prefs.value("captureDraftResolution").toString()):std::wstring{};
    // Keep driver faults and hangs confined to a short-lived helper, including
    // the enumeration used by Resume. Nothing is added to frame delivery.
    log::info("capture-query", std::format("stage=start kind={} hasPreferred={}", kind, !preferred.empty()));
    std::packaged_task<Impl::CaptureQuery()> query([kind, device, preferred, requested, startupFullscreen, exe = captureProbeExe()] {
        Impl::CaptureQuery q;
        q.kind = kind;
        q.device = device;
        q.requestedResolution = requested;
        q.startupFullscreen = startupFullscreen;
        static_cast<CaptureProbeResult&>(q) = runCaptureProbe(exe, kind, device, preferred, requested);
        return q;
    });
    i.captureQuery = query.get_future();
    try {
        std::thread(std::move(query)).detach();
    } catch (const std::system_error& error) {
        i.captureBusy = false;
        i.captureStatus = tr("无法打开视频，请查看诊断");
        log::error("capture-query", error.what());
    }
    emit captureChanged();
}
void QmlPlayerBridge::tickCapture() {
    auto& i = *impl_;
    if (const uint64_t seq = surroundProbeCache().updates.load(std::memory_order_acquire); seq != 0) {
        auto& polled = surroundPolledUpdates();
        if (auto& seen = polled[&i]; seen != seq) {
            seen = seq;
            if (syncSelectedSurroundLayouts(i.captureAudioMissing, i.captureAudioChoice, i.captureDevice, i.captureVideo, i.captureAudio, false)) emit captureChanged();
        }
    }
    if (!i.captureBusy) return;
    if (i.captureQuery.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        if (!i.captureQueryTimedOut && std::chrono::steady_clock::now() - i.captureQueryStarted >= std::chrono::seconds(12)) {
            // Keep ownership of the worker. A driver call can still return,
            // and a second concurrent probe could contend for the same filter.
            i.captureQueryTimedOut = true;
            i.captureStatus = tr("采集设备查询超时。请关闭占用采集卡的软件。如果驱动一直未返回，请重启 Veyra。");
            log::warn("capture-query", std::format("driver query deadline exceeded kind={} elapsedMs=12000",i.captureQueryKind));
            emit captureChanged();
        }
        return;
    }
    Impl::CaptureQuery q;
    try {
        q = i.captureQuery.get();
    } catch (const std::exception& ex) {
        log::error("capture-query", ex.what());
        q.kind = i.captureQueryKind;
        q.device = i.captureDevice;
        q.info.code = E_FAIL;
        q.info.stage = L"Capture query";
    }
    log::info("capture-query", std::format("stage=reply kind={} hr=0x{:08X} video={} audio={} formats={} elapsedMs={}",
        q.kind, uint32_t(q.info.code), q.video.size(), q.audio.size(), q.formats.size(),
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-i.captureQueryStarted).count()));
    const bool timedOut = std::exchange(i.captureQueryTimedOut, false);
    i.captureBusy = false;
    if (i.captureNextQuery) {
        i.loadingCaptureProfile.clear();
        auto next = std::move(*i.captureNextQuery);
        i.captureNextQuery.reset();
        if (!next.startupFullscreen || i.startupFullscreen.awaitingSession())
            queryCapture(next.kind, std::move(next.device), next.startupFullscreen);
        else emit captureChanged();
        return;
    }
    if (q.startupFullscreen && !i.startupFullscreen.awaitingSession()) { emit captureChanged(); return; }
    if (q.kind == 5) {
        // Validate the entire reply before touching the current form. A missing
        // card, endpoint or pixel mode must not silently pick another input.
        const auto name = std::exchange(i.loadingCaptureProfile, QString{});
        const auto p = i.prefs.value("captureProfiles").toMap().value(name).toMap();
        const auto* f = source::selectCaptureFormat(q.formats, -1, wideOf(p.value("format").toString()));
        const auto video = std::ranges::find(q.video, q.device, &source::CaptureDevice::path);
        const auto audio = wideOf(p.value("audio").toString());
        const int mode = p.value("mode").toInt();
        const bool audioOk = mode == source::kCaptureAudioDisabled ||
            (source::captureAudioIsEmbedded(mode) && video != q.video.end() &&
             (mode == source::kCaptureAudioGc573Lpcm || video->hasEmbeddedAudio)) ||
            (!audio.empty() && std::ranges::any_of(q.audio, [&](const auto& d) {
                return d.path == audio && d.audioMode() == mode;
            }));
        const auto channels = p.value("channels").toUInt();
        const auto color = p.value("color").toUInt();
        const auto fps = p.value("fps").toDouble();
        const int ingress = p.value("captureAudioIngress").toInt();
        const int buffer = p.value("captureBufferMode").toInt();
        if (timedOut || FAILED(q.info.code) || q.device != wideOf(p.value("video").toString()) ||
            !p.contains("mode") || !p.contains("channels") || video == q.video.end() || !f || !f->supported || !audioOk ||
            !source::validCaptureColorOverride(color) || !source::validCaptureFrameRate(fps) ||
            !CapturePreferenceStore::validAudioChannels(mode, channels) || ingress < 0 || ingress > 2 || buffer < 0 || buffer > 2) {
            i.captureStatus = tr("采集配置「%1」的设备、格式或音频输入不可用，已保留当前选择").arg(name);
            emit notice(i.captureStatus, true);
            emit captureChanged();
            return;
        }
        auto next = settings();
        next.captureAudio = static_cast<engine::CaptureAudioIngress>(ingress);
        next.captureBuffer = static_cast<source::CaptureBufferMode>(buffer);
        next.forceSdrPreview = p.value("captureForceSdr").toBool();
        next.captureFlipVertical = p.value("captureFlipVertical").toBool();
        if (!i.commit(std::move(next))) {
            emit notice(tr("采集设置保存失败，请检查配置目录是否可写"), true);
            emit captureChanged();
            return;
        }
        for (const char* key : {"captureAudioIngress", "captureBufferMode", "captureForceSdr",
                                "captureFlipVertical", "captureAudioMonitor", "blackmagicNativeCapture", "magewellLowLatency"})
            i.prefs[key] = p.value(key);
        if (source::captureMjpegDecoderAvailable(*f) && p.contains("captureMjpegDecoder")) {
            bool valid = false;
            const int decoder = p.value("captureMjpegDecoder").toInt(&valid);
            if (valid && decoder >= 0 && decoder <= 2)
                i.prefs["captureMjpegDecoder"] = decoder;
        }
        i.captureDevice = q.device;
        i.capturePrefs.videoPath = q.device;
        i.capturePrefs.formatKey = f->key;
        i.capturePrefs.audioMode = mode;
        i.capturePrefs.audioPath = audio;
        i.capturePrefs.audioChannels = channels;
        i.capturePrefs.colorOverride = color;
        i.capturePrefs.deviceColors[q.device] = color;
        i.capturePrefs.requestedFps = fps;
        i.captureDriverFormatKey.clear();
        i.captureRequestedResolution.clear();
        applyPreference(QStringLiteral("captureAudioMonitor"));
        applyPreference(QStringLiteral("magewellLowLatency"));
        if (!i.savePrefs()) emit notice(tr("采集设置保存失败，请检查配置目录是否可写"), true);
    }
    if(FAILED(q.info.code)&&q.formats.empty()){
        if(q.kind!=0&&q.device!=i.captureDevice){emit captureChanged();return;}
        if(q.kind!=0&&q.kind!=4){i.captureFormatList.clear();++i.captureFormatGeneration;i.captureResolutionChoice.clear();i.captureRateChoice.clear();}
        i.captureStatus=tr("读取采集格式失败（%1，0x%2）。%3")
            .arg(utf8Of(q.info.stage), QString::number(quint32(q.info.code),16).toUpper().rightJustified(8,QLatin1Char('0')),
                 uiText(source::captureFailureAdvice(q.info.code)));
        emit notice(i.captureStatus,true);emit captureChanged();return;
    }
    if (q.kind == 0 || q.kind == 2 || q.kind == 5) {
        i.captureVideo = std::move(q.video);
        i.captureAudio = std::move(q.audio);
        if (q.kind == 0) i.captureVirtualAudioInstalled = q.virtualAudioInstalled;
        i.captureListed = true;
    }
    // The remembered rate and audio input, matched against the inputs listed now. Both the
    // panel (kind 0) and 继续上次 (kind 2) need it: the resume path skipped it and connected
    // without sound until the panel was opened once (field report 2026-10-02).
    const auto restoreRememberedAudio = [&i] {
        i.restoreCaptureForm();
    };
    if ((q.kind == 2 || q.kind == 5) && q.device == i.capturePrefs.videoPath) {
        restoreRememberedAudio();
        syncSelectedSurroundLayouts(i.captureAudioMissing, i.captureAudioChoice, i.captureDevice, i.captureVideo, i.captureAudio, true);
    }
    if (q.kind == 0) {
        veyra::log::info("capture-ui", std::format("devices video={} audio={}", i.captureVideo.size(), i.captureAudio.size()));
        // Restore the remembered device; otherwise select the first available one.
        std::wstring pick;
        const auto choices=captureDevices();
        auto allowed=[&](std::wstring_view path){for(const auto& value:choices)if(wideOf(value.toMap().value("id").toString())==path)return true;return false;};
        if(allowed(i.capturePrefs.videoPath))pick=i.capturePrefs.videoPath;
        // The two APIs are separate identities. Restore an explicitly used
        // endpoint, or select a unique native endpoint; never map by ordinal.
        const bool native=i.prefBool("blackmagicNativeCapture",false);
        const auto remembered=wideOf(i.prefs.value(native?"blackmagicNativeLastDevice":"blackmagicDirectShowLastDevice").toString());
        if(pick.empty()&&allowed(remembered))pick=remembered;
        if(pick.empty()&&native){std::vector<std::wstring> candidates;for(const auto& d:i.captureVideo)if(source::decklink::isPath(d.path))candidates.push_back(d.path);if(candidates.size()==1)pick=candidates.front();}
        if (pick.empty() && !choices.empty() && i.capturePrefs.videoPath.empty()&&!native) pick=wideOf(choices.front().toMap().value("id").toString());
        i.captureStatus = i.captureVideo.empty() ? tr("未找到采集设备。连接后点击刷新。")
                        : pick.empty() ? tr("上次采集设备未连接。插回后刷新，或手动选择其他设备。") : QString();
        if (!pick.empty()) {
            i.captureDevice.clear();
            setCaptureDeviceId(utf8Of(pick));
            if (pick == i.capturePrefs.videoPath) {
                restoreRememberedAudio();
                syncSelectedSurroundLayouts(i.captureAudioMissing, i.captureAudioChoice, i.captureDevice, i.captureVideo, i.captureAudio, true);
            }
        }else{setCaptureDeviceId({});if(native)i.captureStatus=tr("请选择 BMD 原生设备；若列表中没有，请安装 Desktop Video 驱动。多个设备不会自动猜选。");}
        emit captureChanged();
        return;
    }
    if (q.device != i.captureDevice) { emit captureChanged(); return; }   // stale answer
    if(q.kind==4&&!source::captureResolutionSample(q.formats,q.requestedResolution)){
        i.captureStatus=tr("驱动未提供该分辨率，或尺寸不符合步进要求；原选择已保留。");
        emit notice(i.captureStatus,true);emit captureChanged();return;
    }
    i.captureFormatList = std::move(q.formats);
    ++i.captureFormatGeneration;
    const bool remembered = i.captureDevice == i.capturePrefs.videoPath;
    const std::wstring driverSelection = i.captureDriverFormatKey.empty() ? i.captureFormatKey : i.captureDriverFormatKey;
    if (q.kind == 3) i.captureDriverFormatKey.clear();
    i.captureFormatKey.clear();
    if (q.kind == 3 && !driverSelection.empty()) {
        if (const auto* f = source::selectCaptureFormat(i.captureFormatList, -1, driverSelection)) i.captureFormatKey = f->key;
    } else if (remembered && !i.capturePrefs.formatKey.empty()) {
        if (const auto* f = source::selectCaptureFormat(i.captureFormatList, -1, i.capturePrefs.formatKey)) i.captureFormatKey = f->key;
    }
    i.captureResolutionChoice.clear();i.captureRateChoice.clear();
    if(const auto* f=selectedCaptureFormat(i.captureFormatList,i.captureFormatKey)){
        i.captureResolutionChoice=source::captureResolutionId(*f);i.captureRateChoice=source::captureFrameRateGroupId(*f);
    }else if(remembered&&i.capturePrefs.formatKey.empty()&&wideOf(i.prefs.value("captureDraftDevice").toString())==i.captureDevice){
        const auto resolution=wideOf(i.prefs.value("captureDraftResolution").toString());
        const auto rate=wideOf(i.prefs.value("captureDraftRate").toString());
        if(source::captureResolutionSample(i.captureFormatList,resolution)){
            i.captureResolutionChoice=resolution;
            if(const auto* sample=source::captureRateSample(i.captureFormatList,resolution,rate))i.captureRateChoice=source::captureFrameRateGroupId(*sample);
        }
    }
    if(q.kind==4){
        i.captureResolutionChoice=q.requestedResolution;i.captureFormatKey.clear();
        if(const auto* rate=source::captureDefaultFrameRate(i.captureFormatList,i.captureResolutionChoice))i.captureRateChoice=source::captureFrameRateGroupId(*rate);
        if(!i.persistCaptureSelection(true))emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    }
    if(!i.captureFormatKey.empty()&&!i.persistCaptureSelection())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    i.captureStatus = i.captureFormatList.empty() ? tr("驱动未提供可解析的视频格式，请检查设备与驱动后刷新。")
                    : i.captureFormatKey.empty() ? (!i.capturePrefs.formatKey.empty()?tr("此采集卡无此格式，请重新选择分辨率、帧率和像素格式。"):tr("先选择分辨率，再选择该分辨率支持的帧率和像素格式"))
                    : q.kind == 3 ? tr("驱动设置已关闭。请核对所选格式与设备帧率，再连接。")
                    : source::decklink::isPath(i.captureDevice) ? tr("原生采集先确认有效信号；请在设备列表选择对应的 HDMI/SDI 输入，支持自动检测的卡建议选择自动。Driver 保留驱动当前输入。")
                    : captureBlackmagicDevice() ? tr("请选择与输入信号一致的格式。驱动默认格式不代表检测到的信号。")
                    : tr("连接后使用当前增强设置。格式与音频变更需要重新连接。");
    if(q.info.partial)i.captureStatus=tr("部分采集能力读取失败（%1，0x%2）；当前列表可能不完整，请刷新重试。")
        .arg(utf8Of(q.info.stage),QString::number(quint32(q.info.code),16).rightJustified(8,QLatin1Char('0')));
    veyra::log::info("capture-ui", std::format("formats={} selected={} raw={} rejected={} partial={} fallback={}", i.captureFormatList.size(), !i.captureFormatKey.empty(),q.info.advertised,q.info.rejected,q.info.partial,q.info.fallback));
    emit captureChanged();
    if (q.kind == 5) {
        emit preferencesChanged();
        emit settingsChanged();
    }
    if (q.kind == 2 && !timedOut) {
        if (i.captureFormatKey.empty()) emit notice(tr("上次的采集格式不可用，请在采集卡面板重新选择"), true);
        else startCaptureSession(q.startupFullscreen);
    }
}
bool QmlPlayerBridge::startCaptureSession() { return startCaptureSession(false); }

bool QmlPlayerBridge::startCaptureSession(bool startupFullscreen) {
    log::info("capture-ui", std::format("stage=start-request busy={} fullscreen={}", captureQueryBusy(), startupFullscreen));
    if (!acceptSourceRequest(startupFullscreen)) return false;
    auto& i = *impl_;
    if (i.captureQueryTimedOut) { emit notice(i.captureStatus, true); return false; }
    if (captureQueryBusy()) { emit notice(tr("设备查询或驱动设置尚未完成"), true); return false; }
    int device = -1;
    for (size_t k = 0; k < i.captureVideo.size(); ++k) if (i.captureVideo[k].path == i.captureDevice) device = int(k);
    const auto* format = source::selectCapturePixelFormat(i.captureFormatList,i.captureResolutionChoice,i.captureRateChoice,i.captureFormatKey);
    if(source::decklink::isPath(i.captureDevice)!=i.prefBool("blackmagicNativeCapture",false)&&captureBlackmagicDevice()){
        emit notice(tr("采集接口已切换，请刷新并重新选择设备和格式"),true);return false;
    }
    if(device<0){emit notice(tr("请先选择采集设备和格式"),true);return false;}
    if(!format){emit notice(i.captureFormatKey.empty()&&i.capturePrefs.formatKey.empty()?tr("请先选择分辨率和像素格式"):tr("此采集卡无此格式，请重新选择分辨率、帧率和像素格式。"),true);return false;}
    if(!format->supported){emit notice(tr("设备提供此格式，但当前播放器不支持其尺寸或像素布局，请选择其他格式"),true);return false;}
    if(i.captureAudioMissing){emit notice(tr("上次的音频输入未连接，请插回设备或重新选择音频输入"),true);return false;}
    const int audio = i.captureAudioChoice;
    const source::CaptureDevice* audioDevice = audio >= 0 && size_t(audio) < i.captureAudio.size() ? &i.captureAudio[size_t(audio)] : nullptr;
    if (audioDevice && audioDevice->virtualSpeaker) {
        if (captureVirtualAudioBusy()) {
            emit notice(tr("正在处理 VB-CABLE 安装器…"), true);
            return false;
        }
        const auto outputs = sink::enumerateRenderEndpoints();
        const auto preferred = wideOf(i.prefString("audioDevice"));
        auto output = std::find_if(outputs.begin(), outputs.end(), [&](const auto& device) { return device.id == preferred; });
        if (output == outputs.end())
            output = std::find_if(outputs.begin(), outputs.end(), [](const auto& device) { return device.isDefault; });
        if (output != outputs.end() && output->id == audioDevice->path) {
            emit notice(tr("虚拟扬声器回录需要将音频输出设为真实耳机或音箱"), true);
            return false;
        }
    }
    const auto path = source::CaptureCardSource::makeCapturePath(unsigned(device), i.captureVideo[size_t(device)], format->index, audio,
                                                                 audioDevice, i.captureColor, i.captureFps, format->key, i.captureAudioChannels,
                                                                 captureMjpegEligible() ? static_cast<source::MjpegDecoderMode>(captureMjpegDecoder())
                                                                                        : source::MjpegDecoderMode::Legacy);
    if (path.empty()) { emit notice(tr("无法生成采集连接参数"), true); return false; }
    if(!i.persistCaptureSelection())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);
    i.facade.noteCaptureSession({i.captureDevice, format->key, i.facade.presets().entries().empty() ? std::wstring{} : wideOf(currentPresetName()),
                                 i.captureFps > 0 ? i.captureFps : format->fps, true});
    veyra::log::info("capture-ui", std::format("connect format={} audio={} color={} fps={}", QString::fromStdWString(format->label).toStdString(), audio, i.captureColor, i.captureFps));
    i.prefs["captureDeviceName"] = utf8Of(i.captureVideo[size_t(device)].name);
    if(captureBlackmagicDevice())i.prefs[source::decklink::isPath(i.captureDevice)?"blackmagicNativeLastDevice":"blackmagicDirectShowLastDevice"]=utf8Of(i.captureDevice);
    rememberSource(QStringLiteral("capture"), utf8Of(i.captureVideo[size_t(device)].name));
    i.prefs["captureFormatLabel"] = utf8Of(format->label);
    i.savePrefs();
    // Started beside the capture open, not after it. A running PS5 stream still
    // holds the console's slot until the capture replaces it; the tick starts
    // PS5 手柄控制 once the capture card is live instead.
    if (i.prefBool("ps5CaptureControl", false) && !i.snapshot.remotePlay) startPs5Control(false);
    openSourceUri(path, i.captureVideo[size_t(device)].name, false, startupFullscreen);
    emit snapshotChanged();
    return true;
}
void QmlPlayerBridge::openSourceUri(const std::wstring& uri, const std::wstring& label, bool screenFill,
                                   bool startupFullscreen) {
    if (!acceptSourceRequest(startupFullscreen)) return;
    impl_->screenCropPreview = false;
    rememberPosition(true);
    emit mediaOpenRequested();
    impl_->openingSource = true;
    impl_->openingSessionId = 0;
    impl_->sourceLabel = label;
    impl_->resumeSession = 0;
    impl_->screenFillActive = screenFill;
    const bool screen = uri.starts_with(L"screen:");
    veyra::log::info("capture-ui", "open uri " + QString::fromStdWString(uri).toStdString());
    openAfterLivePage(screen ? tr("正在开始屏幕捕获…") : tr("正在打开采集设备 · %1").arg(utf8Of(label)), [this, uri, startupFullscreen] {
        if (impl_->preOpen) impl_->preOpen();
        impl_->engine.previewView({});
        impl_->engine.open(impl_->videoWindow, uri, impl_->options);
        bindOpeningSession(startupFullscreen);
        refreshSubtitles({});
    }, screen ? QStringLiteral("min") : QStringLiteral("pro"), startupFullscreen);
}

void QmlPlayerBridge::openAfterLivePage(const QString& pending, std::function<void()> open, const QString& homeTarget,
                                       bool startupFullscreen) {
    const int gen = ++impl_->liveOpenGen;
    const bool fromHome = impl_->currentPage.isEmpty() || impl_->currentPage == QLatin1String("home");
    if (fromHome) emit navigate(homeTarget);
    if (!fromHome) {
        impl_->pendingLiveText.clear(); open(); return;
    }
    // Open after the destination has laid out its video viewport. Cinema also
    // needs this delay for its window-height animation.
    impl_->pendingLiveText = pending;
    emit snapshotChanged();
    const int delay = reducedMotion() ? 0 : 820;
    veyra::log::info("ui-live-open", std::format("deferred ms={} gen={}", delay, gen));
    QTimer::singleShot(delay, this, [this, gen, startupFullscreen, open = std::move(open)] {
        if (gen != impl_->liveOpenGen) { veyra::log::info("ui-live-open", std::format("superseded gen={}", gen)); return; }
        impl_->pendingLiveText.clear();
        if (startupFullscreen && !impl_->startupFullscreen.awaitingSession()) {
            impl_->openingSource = false;
        } else {
            veyra::log::info("ui-live-open", std::format("open gen={}", gen));
            open();
        }
        emit snapshotChanged();
    });
}

// Force-SDR and vertical flip are real settings the engine already carries, so
// these are genuine controls rather than placeholders.
bool QmlPlayerBridge::captureForceSdr() const { return settings().forceSdrPreview; }
void QmlPlayerBridge::setCaptureForceSdr(bool value) {
    auto s = settings();
    if (s.forceSdrPreview == value) return;
    s.forceSdrPreview = value;
    if(impl_->commit(std::move(s))){impl_->prefs["captureForceSdr"]=value;if(!impl_->savePrefs())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);}
    emit settingsChanged();
}
bool QmlPlayerBridge::captureFlipVertical() const { return settings().captureFlipVertical; }
void QmlPlayerBridge::setCaptureFlipVertical(bool value) {
    auto s = settings();
    if (s.captureFlipVertical == value) return;
    s.captureFlipVertical = value;
    if(impl_->commit(std::move(s))){impl_->prefs["captureFlipVertical"]=value;if(!impl_->savePrefs())emit notice(tr("采集设置保存失败，请检查配置目录是否可写"),true);}
    emit settingsChanged();
}

// --- screen capture ----------------------------------------------------------
namespace {
// An adapter's name by LUID (DXGI). Cached: neither changes while the program runs.
QString adapterName(uint64_t luid) {
    static std::map<uint64_t, QString> names;
    if (const auto it = names.find(luid); it != names.end()) return it->second;
    QString name;
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 d{};
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->EnumAdapterByLuid(LUID{DWORD(luid & 0xFFFFFFFFu), LONG(luid >> 32)}, IID_PPV_ARGS(&adapter))) &&
        SUCCEEDED(adapter->GetDesc1(&d)))
        name = QString::fromWCharArray(d.Description);
    return names[luid] = name;
}
}

QVariantList QmlPlayerBridge::screenTargets() const {
    // Enumerated from the source for the chosen kind; cached until refreshed so a
    // binding re-evaluation does not walk every window again.
    QVariantList out;
    // Issue #107: a target whose display another GPU drives is copied between the
    // GPUs by Windows on every frame; the dialog names both adapters.
    const auto* engine = engineAdapterDesc();
    const uint64_t processing = engine ? uint64_t(uint32_t(engine->AdapterLuid.HighPart)) << 32 | engine->AdapterLuid.LowPart : 0;
    for (const auto& target : impl_->screenList) {
        QVariantMap item;
        item["id"] = QString::number(target.handle);
        QString label = QString::fromWCharArray(target.name.c_str());
        // A window on another virtual desktop (Win+Ctrl+D) is captured without
        // switching to it; the label names that desktop as Task View shows it.
        if (target.otherDesktop) {
            const QString name = QString::fromStdWString(target.desktopName);
            const QString desktop = !target.desktopNumber ? tr("其他桌面")
                : name.isEmpty() ? tr("桌面 %1").arg(target.desktopNumber)
                : tr("桌面 %1 · %2").arg(target.desktopNumber).arg(name);
            label = QStringLiteral("[%1] %2").arg(desktop, label);
        }
        if (target.width > 0)
            label += QStringLiteral(" · %1x%2").arg(target.width).arg(target.height);
        if (target.refresh > 0) label += QStringLiteral(" · %1Hz").arg(target.refresh);
        item["label"] = label;
        item["width"] = int(target.width);
        item["height"] = int(target.height);
        item["otherDesktop"] = target.otherDesktop;
        item["desktop"] = int(target.desktopNumber);
        if (processing && target.displayAdapter && target.displayAdapter != processing) {
            item["otherGpu"] = true;
            item["displayGpu"] = adapterName(target.displayAdapter);
            item["processingGpu"] = QString::fromWCharArray(engine->Description);
        }
        out << item;
    }
    return out;
}
QVariantMap QmlPlayerBridge::screenOptions() const {
    QVariantMap d{{"kind", 0}, {"method", 0}, {"fps", 0}, {"cursor", true}, {"fill", false},
                  {"left", 0}, {"top", 0}, {"right", 0}, {"bottom", 0}};
    const auto saved = impl_->prefs.value("screen").toMap();
    for (auto it = saved.begin(); it != saved.end(); ++it) if (d.contains(it.key())) d[it.key()] = it.value();
    if (d.value("kind").toInt() == 0) d["method"] = 0;           // DXGI is monitors only
    if (d.value("method").toInt() == 1) d["cursor"] = false;     // and has no pointer
    return d;
}
bool QmlPlayerBridge::setScreenOption(const QString& key, const QVariant& value) {
    static const QHash<QString, std::pair<int, int>> ranges{{"kind", {0, 1}}, {"method", {0, 1}}, {"fps", {0, 5}},
        {"left", {0, 16384}}, {"top", {0, 16384}}, {"right", {0, 16384}}, {"bottom", {0, 16384}}};
    auto saved = impl_->prefs.value("screen").toMap();
    if (ranges.contains(key)) {
        bool ok = false; const int n = value.toInt(&ok);
        const auto [low, high] = ranges.value(key);
        if (!ok || n < low || n > high) { emit notice(tr("数值超出范围"), true); return false; }
        saved[key] = n;
    } else if (key == QLatin1String("cursor") || key == QLatin1String("fill")) {
        saved[key] = value.toBool();
    } else return false;
    impl_->prefs["screen"] = saved;
    impl_->savePrefs();
    if (key == QLatin1String("kind")) { impl_->screenTarget.clear(); refreshCaptureTargets(); }
    emit captureChanged();
    return true;
}
bool QmlPlayerBridge::startScreenCapture(bool cropPreview) {
    const auto o = screenOptions();
    const auto target = std::find_if(impl_->screenList.begin(), impl_->screenList.end(), [this](const auto& item) {
        return QString::number(item.handle) == impl_->screenTarget;
    });
    if (target == impl_->screenList.end()) { emit notice(tr("先选择一个捕获目标"), true); return false; }
    source::ScreenCaptureOptions value;
    value.kind = target->kind;
    value.target = target->handle;
    constexpr unsigned rates[] = {0, 30, 60, 120, 144, 240};
    value.method = source::ScreenCaptureMethod(o.value("method").toInt());
    value.fps = rates[std::clamp(o.value("fps").toInt(), 0, 5)];
    value.cursor = o.value("cursor").toBool();
    value.left = o.value("left").toUInt(); value.top = o.value("top").toUInt();
    value.right = o.value("right").toUInt(); value.bottom = o.value("bottom").toUInt();
    if (cropPreview) value.left = value.top = value.right = value.bottom = 0;
    veyra::log::info("screen-ui", std::format("start kind={} method={} fps={} cursor={} crop={},{},{},{} fill={} otherVirtualDesktop={}", int(value.kind), int(value.method),
        value.fps, value.cursor, value.left, value.top, value.right, value.bottom, o.value("fill").toBool(), target->otherDesktop));
    openSourceUri(value.uri(), wideOf(screenTargetLabel()), !cropPreview && o.value("fill").toBool());
    impl_->screenCropPreview = cropPreview;
    impl_->liveKind = QStringLiteral("screen");
    impl_->liveLabel = screenTargetLabel();
    impl_->screenFitClient = impl_->screenFitImage = QSize();
    if(cropPreview) applyAspect(true);
    emit compareChanged();
    if(!cropPreview) rememberSource(QStringLiteral("screen"), screenTargetLabel());
    return true;
}
bool QmlPlayerBridge::applyScreenCrop(int left,int top,int right,int bottom) {
    if (!impl_->screenCropPreview || impl_->openingSource || sourceKind() != QLatin1String("screen") ||
        std::min({left,top,right,bottom}) < 0 ||
        int64_t(left)+right+16 > sourceWidth() || int64_t(top)+bottom+16 > sourceHeight()) {
        emit notice(tr("裁剪范围超出画面"),true);
        return false;
    }
    const auto previous=impl_->prefs.value("screen");
    auto crop=previous.toMap();
    crop["left"]=left; crop["top"]=top; crop["right"]=right; crop["bottom"]=bottom;
    impl_->prefs["screen"]=crop;
    if (!startScreenCapture()) { impl_->prefs["screen"]=previous; return false; }
    impl_->savePrefs();
    emit captureChanged();
    return true;
}
QString QmlPlayerBridge::screenTargetId() const { return impl_->screenTarget; }
void QmlPlayerBridge::setScreenTargetId(const QString& value) {
    impl_->screenTarget = value;
    emit captureChanged();
}
QString QmlPlayerBridge::screenTargetLabel() const {
    const QString id = screenTargetId();
    if (id.isEmpty()) return tr("未选择目标");
    for (const auto& item : screenTargets()) {
        if (item.toMap().value(QStringLiteral("id")).toString() == id)
            return item.toMap().value(QStringLiteral("label")).toString();
    }
    return tr("目标已失效");
}
void QmlPlayerBridge::refreshCaptureTargets() {
    const int kind = screenOptions().value("kind").toInt();
    impl_->screenList = source::ScreenCaptureSource::targets(kind == 1 ? source::ScreenTargetKind::Monitor : source::ScreenTargetKind::Window);
    bool stillThere = false;
    for (const auto& t : impl_->screenList) stillThere = stillThere || QString::number(t.handle) == impl_->screenTarget;
    if (!stillThere) impl_->screenTarget = impl_->screenList.empty() ? QString() : QString::number(impl_->screenList.front().handle);
    emit captureChanged();
}

// --- 一键适配 ----------------------------------------------------------------
namespace {
// Physical size, refresh rate and Windows HDR state of the monitor the window is on. Read on
// demand (a button press and the panel's refreshes), cached for 2 s per monitor.
source::CaptureAdaptDisplay captureAdaptDisplayOf(HWND window) {
    static HMONITOR cachedMonitor = nullptr;
    static source::CaptureAdaptDisplay cached;
    static ULONGLONG cachedAt = 0;
    HMONITOR monitor = window ? MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    const ULONGLONG now = GetTickCount64();
    if (monitor && monitor == cachedMonitor && now - cachedAt < 2000) return cached;
    source::CaptureAdaptDisplay d;
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (monitor && GetMonitorInfoW(monitor, &info)) {
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        if (EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
            d.width = mode.dmPelsWidth; d.height = mode.dmPelsHeight;
            d.refreshHz = mode.dmDisplayFrequency > 1 ? double(mode.dmDisplayFrequency) : 0.0;
        }
    }
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (monitor && SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        for (UINT a = 0; !d.hdrKnown && factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
            Microsoft::WRL::ComPtr<IDXGIOutput> output;
            for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
                DXGI_OUTPUT_DESC desc{};
                if (FAILED(output->GetDesc(&desc)) || desc.Monitor != monitor) continue;
                Microsoft::WRL::ComPtr<IDXGIOutput6> output6;
                DXGI_OUTPUT_DESC1 desc1{};
                if (SUCCEEDED(output.As(&output6)) && SUCCEEDED(output6->GetDesc1(&desc1))) {
                    d.hdr = desc1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
                    d.hdrKnown = true;
                    if (!d.width) {
                        d.width = UINT(desc1.DesktopCoordinates.right - desc1.DesktopCoordinates.left);
                        d.height = UINT(desc1.DesktopCoordinates.bottom - desc1.DesktopCoordinates.top);
                    }
                }
                break;
            }
        }
    }
    cachedMonitor = monitor; cached = d; cachedAt = now;
    return d;
}
}

QVariantMap QmlPlayerBridge::captureAutoAdapt(int game) const {
    HWND window = impl_->videoWindow;
    if (!IsWindow(window)) {
        window = nullptr;
        if (auto* focused = QGuiApplication::focusWindow()) window = reinterpret_cast<HWND>(focused->winId());
        else for (auto* w : QGuiApplication::topLevelWindows()) if (w->isVisible()) { window = reinterpret_cast<HWND>(w->winId()); break; }
    }
    const auto display = captureAdaptDisplayOf(window);
    const auto gameType = static_cast<source::CaptureAdaptGame>(std::clamp(game, 0, 3));
    const auto result = source::planCaptureAdapt(impl_->captureFormatList, display);
    QVariantMap out;
    out["busy"] = captureQueryBusy();
    out["deviceCount"] = int(captureDevices().size());
    out["ready"] = !captureQueryBusy() && !impl_->captureFormatList.empty();
    QString tierLabel;
    switch (result.tier) {
    case source::CaptureAdaptTier::Entry1080p60: tierLabel = tr("入门级：最高 1080p60 / 2K30（如 MS2131）"); break;
    case source::CaptureAdaptTier::Usb5G: tierLabel = tr("5G 级：4K30 / 2K60"); break;
    case source::CaptureAdaptTier::Usb10G: tierLabel = tr("10G 级：4K60"); break;
    case source::CaptureAdaptTier::Flagship: tierLabel = tr("旗舰级：4K60 各种格式（PCIe / 20G）"); break;
    case source::CaptureAdaptTier::Unknown: tierLabel = tr("按这张卡实际支持的格式推荐"); break;
    }
    out["tierLabel"] = tierLabel;
    QString displayLabel = display.width ? QStringLiteral("%1 × %2").arg(display.width).arg(display.height) : tr("未知分辨率");
    if (display.refreshHz > 1) displayLabel += QStringLiteral(" · %1 Hz").arg(qRound(display.refreshHz));
    displayLabel += QStringLiteral(" · ") + (!display.hdrKnown ? tr("HDR 状态未知") : display.hdr ? tr("Windows HDR 已开启") : tr("Windows HDR 未开启"));
    out["display"] = QVariantMap{{"width", int(display.width)}, {"height", int(display.height)}, {"refreshHz", display.refreshHz},
                                 {"hdr", display.hdr}, {"hdrKnown", display.hdrKnown}, {"label", displayLabel}};
    auto contentLabel = [this](int rate) {
        switch (rate) {
        case 0: return tr("去重：关闭（每帧都保留）");
        case 5: return tr("去重：60→30（智能兼容）");
        case 6: return tr("去重：固定 60→30");
        default: return tr("去重：自动识别帧率");
        }
    };
    QVariantList plans;
    for (const auto& p : result.plans) {
        const auto& f = *p.format;
        QString title, note;
        QStringList tags;
        tags << (p.latency == 0 ? tr("低延迟") : p.latency == 1 ? tr("中延迟") : tr("高延迟"));
        if (p.id == "low-latency") {
            title = tr("低延迟");
            note = f.fps > 47 && f.fps < 62 && (gameType == source::CaptureAdaptGame::Stable30 || gameType == source::CaptureAdaptGame::Unstable30)
                ? tr("60 帧采集，30 帧游戏由去重压回 30 帧：比用 30 帧采集延迟更低")
                : tr("非压缩格式，采集到显示的延迟最低");
        } else if (p.id == "hdr") {
            title = tr("HDR 画面");
            tags << tr("自动 HDR · PQ");
            if (p.pixel.chroma == source::CaptureAdaptChroma::Yuv422) tags << QStringLiteral("4:2:2 10-bit");
            note = p.available ? tr("10-bit HDR（优先 Y210/P210 4:2:2 高规格）。颜色直接设为 HDR · PQ，避免画面发灰")
                               : tr("Windows 没有为这台显示器开启 HDR：先在“设置 → 系统 → 屏幕 → 使用 HDR”中打开，再选这个方案");
        } else if (p.id == "supersample-4k") {
            title = tr("4K 超采画质");
            tags << tr("4K 超采");
            note = tr("即使当前是 2K/1080p 屏幕，采集 4K 画面再缩放到屏幕可获得更锐利的边缘与细节，保留更大画质选择空间");
        } else if (p.id == "native") {
            title = tr("原生分辨率");
            note = tr("保留屏幕的原生清晰度，但只能 30 帧采集，延迟比 60 帧方案高一些");
        } else if (p.id == "rgb") {
            title = tr("SDR 高规格");
            tags << QStringLiteral("RGB 4:4:4");
            note = tr("RGB 没有色度压缩，文字和细线更锐利；占用的带宽和显卡更多");
        } else if (p.id == "high-refresh") {
            title = tr("高刷新率");
            note = tr("适合主机的 120 帧模式：游戏、主机和屏幕都要是 120 Hz");
        } else if (p.id == "light") {
            title = tr("低负载");
            note = tr("2K 采集：后面的画质增强和补帧，显卡负担约为 4K 的一半");
        } else if (p.id == "mjpeg") {
            title = tr("仅压缩格式");
            note = tr("这张卡只有压缩格式（MJPEG）能用：需要解码，延迟和画质都不如非压缩格式");
        }
        if (p.recommended) tags.prepend(tr("推荐"));
        const int contentRate = source::captureAdaptContentRate(gameType, f.fps);
        plans << QVariantMap{{"id", QString::fromStdString(p.id)}, {"key", utf8Of(f.key)}, {"title", title}, {"note", note},
                             {"tags", tags}, {"format", QStringLiteral("%1 × %2 · %3 fps · %4").arg(f.width).arg(f.height)
                                                           .arg(QString::number(f.fps, 'f', std::abs(f.fps - std::round(f.fps)) < 0.01 ? 0 : 2)).arg(utf8Of(f.pixel))},
                             {"colorSpace", p.colorSpace}, {"contentRate", contentRate}, {"contentLabel", contentLabel(contentRate)},
                             {"latency", p.latency}, {"recommended", p.recommended}, {"available", p.available},
                             {"selected", f.key == impl_->captureFormatKey && int(source::captureColorSpace(impl_->captureColor)) == p.colorSpace}};
    }
    out["plans"] = plans;
    return out;
}

bool QmlPlayerBridge::applyCaptureAutoAdapt(const QString& key, int colorSpace, int contentRate) {
    if (captureQueryBusy()) { emit notice(tr("采集卡还在查询中，请稍候"), true); return false; }
    const auto* format = source::selectCaptureFormat(impl_->captureFormatList, -1, wideOf(key));
    if (!format) { emit notice(tr("此采集卡无此格式，请重新选择分辨率、帧率和像素格式。"), true); return false; }
    setCaptureFormatKey(key);
    if (impl_->captureFormatKey != format->key) return false;
    // Colour and range together: a per-device override from an earlier session (HDR · PQ
    // on an SDR plan, or a forced range) is what leaves the picture grey or neon.
    impl_->captureColor = source::captureColorOverride(unsigned(std::clamp(colorSpace, 0, 3)), 0u);
    // Automatically match the card's audio input if none is chosen (or disconnected)
    // and enable local audio monitoring so sound plays immediately out of the box.
    bool autoPickedAudio = false;
    if (impl_->captureAudioChoice == source::kCaptureAudioDisabled || impl_->captureAudioMissing) {
        if (const auto audio = source::CaptureCardSource::recommendCaptureAudio(
                impl_->captureDevice, impl_->captureVideo, impl_->captureAudio)) {
            impl_->captureAudioChoice = *audio;
            impl_->captureAudioChannels = 0;
            impl_->captureAudioMissing = false;
            autoPickedAudio = true;
            syncSelectedSurroundLayouts(impl_->captureAudioMissing, impl_->captureAudioChoice, impl_->captureDevice, impl_->captureVideo, impl_->captureAudio, true);
        }
    }
    if (!impl_->prefBool("captureAudioMonitor", true)) {
        setPreference(QStringLiteral("captureAudioMonitor"), true);
    }
    if (!impl_->persistCaptureSelection()) emit notice(tr("采集设置保存失败，请检查配置目录是否可写"), true);
    setContentRate(contentRate);
    veyra::log::info("capture-auto-adapt", std::format("applied key={} colorSpace={} contentRate={} audioChoice={} autoAudio={} monitor=1",
        std::string(key.toUtf8().constData()), colorSpace, contentRate, impl_->captureAudioChoice, autoPickedAudio));
    emit captureChanged();
    emit notice(autoPickedAudio
        ? tr("已应用一键适配方案（已自动匹配采集音频并开启本机监听），点击“连接并开始”即可")
        : tr("已应用一键适配方案（已开启本机音频监听），点击“连接并开始”即可"), false);
    return true;
}


// What the running source's transfer actually resolved to. The colour panel shows it
// so "the stream declared SDR" can be told apart from "we fell back to SDR", which is
// what decides whether the switch below is needed.
QString QmlPlayerBridge::fileColorSource() const {
    return QString::fromLatin1(pipeline::colorSourceName(impl_->snapshot.sourceColorSource));
}

// "HLG auto-detect". A global setting (not per address): it describes what the
// viewer's IPTV feeds look like, not one channel. 0 = off, 1 = on (10/16-bit only),
// 2 = on with 8-bit compatibility (carrier transcodes).
int QmlPlayerBridge::iptvHlgMode() const {
    // Clamped: a hand-edited preferences file (or a value from a future build) must
    // not leave the setting row blank, which is what an out-of-range current value
    // does to the segmented control. An out-of-range value would also be treated as
    // "on" by the inference, so the UI and the behaviour would disagree.
    return std::clamp(impl_->prefInt("iptvHlgCompatibility", 0), 0, 2);
}

void QmlPlayerBridge::setIptvHlgMode(int mode) {
    if (mode < 0 || mode > 2) return;
    if (iptvHlgMode() == mode) return;
    impl_->prefs[QStringLiteral("iptvHlgCompatibility")] = mode;
    if (!impl_->savePrefs()) {
        emit notice(tr("HLG 自动识别设置保存失败，请检查配置目录是否可写"), true);
        return;
    }
    static const char* kEffect[] = {
        "left on the SDR fallback",
        "read as HLG (10/16-bit only)",
        "read as HLG (10/16-bit, plus 8-bit compatibility)",
    };
    veyra::log::info("ui-color", std::format(
        "HLG auto-detect mode={} (broad-gamut streams with no declared transfer: {}; "
        "effective at the next open)", mode, kEffect[mode]));
    emit captureChanged();
}

} // namespace veyra::ui
