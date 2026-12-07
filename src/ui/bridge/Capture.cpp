// QML bridge: Capture responsibilities.
#include "../QmlPlayerBridge_p.h"
#include "veyra/source/CaptureAutoAdapt.h"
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
static std::vector<source::CaptureDevice> captureAudioDeviceDetails() {
    return source::CaptureCardSource::deviceDetails(true, true);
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
        std::thread([key = std::move(key), gen] {
            unsigned mask = 0;
            const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (SUCCEEDED(initialized) || initialized == RPC_E_CHANGED_MODE) {
                try {
                    for (const unsigned ch : source::CaptureCardSource::probeSurroundPcmLayouts(key.path, key.audio))
                        if (ch < 32) mask |= (1u << ch);
                } catch (...) {}
                if (SUCCEEDED(initialized)) CoUninitialize();
            }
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
        ? uiText(device.name).replace(QStringLiteral("Driver input"), uiText(L"Driver input")) : utf8Of(device.name);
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
        // live-streaming tools) only have a software moniker. One-click adaptation picks among real cards.
        const bool virtualCamera = !native && !(d.path.size() > 4 && d.path.compare(0, 4, L"\\\\?\\") == 0);
        out << QVariantMap{{"id", utf8Of(d.path)}, {"label", captureDeviceUiLabel(d)}, {"embeddedAudio", d.hasEmbeddedAudio},
                           {"virtual", virtualCamera}};
    }
    return out;
}
QString QmlPlayerBridge::captureDeviceId() const { return utf8Of(impl_->captureDevice); }
void QmlPlayerBridge::setCaptureDeviceId(const QString& value) {
    if (impl_->captureDriverSettingsOpen) return;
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
    if(!impl_->persistCaptureSelection())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
    if (!impl_->captureDevice.empty()) queryCapture(1, impl_->captureDevice);
    emit captureChanged();
}
QString QmlPlayerBridge::captureDeviceLabel() const {
    for (const auto& d : impl_->captureVideo) if (d.path == impl_->captureDevice) return captureDeviceUiLabel(d);
    return impl_->captureDevice.empty() ? tr("No device selected") : tr("Device not connected");
}
static QString captureFormatUiLabel(const source::CaptureFormat& f, const std::wstring& device) {
    auto label=uiText(f.label);
    if(source::decklink::isPath(device))label=label.replace(QStringLiteral("Progressive"),QmlPlayerBridge::tr("Progressive")).replace(QStringLiteral("Interlaced"),QmlPlayerBridge::tr("Interlaced"));
    if(source::captureMjpegFormat(f))label+=uiText(L" (not recommended)");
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
        impl_->captureStatus=tr("This capture card does not offer this format. Choose a supported resolution, frame rate and pixel format.");
        emit notice(impl_->captureStatus,true);emit captureChanged();return;
    }
    if (impl_->captureFormatKey == format->key && impl_->captureResolutionChoice == source::captureResolutionId(*format) && impl_->captureRateChoice == source::captureFrameRateGroupId(*format)) return;
    impl_->captureResolutionChoice=source::captureResolutionId(*format);
    impl_->captureRateChoice=source::captureFrameRateGroupId(*format);
    impl_->captureFormatKey = format->key;
    impl_->captureStatus.clear();
    if(!impl_->persistCaptureSelection(true))emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
    emit captureChanged();
}
namespace {
QVariantList captureChoiceList(const std::vector<source::CaptureFormatOption>& options) {
    QVariantList out;
    for (const auto& option : options)
        out << QVariantMap{{"id", utf8Of(option.id)}, {"label", uiText(option.label)+(option.discouraged?uiText(L" (not recommended)"):QString{})}, {"disabled",option.disabled},{"danger",option.discouraged}};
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
        emit notice(tr("This capture card does not offer this format. Choose a supported resolution, frame rate and pixel format."),true);return;
    }
    impl_->captureResolutionChoice=wide;
    if(!source::captureRateSample(impl_->captureFormatList,wide,impl_->captureRateChoice))
        if(const auto* rate=source::captureDefaultFrameRate(impl_->captureFormatList,wide))impl_->captureRateChoice=source::captureFrameRateGroupId(*rate);
    impl_->captureFormatKey.clear();
    if(!impl_->persistCaptureSelection(true))emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
    emit captureChanged();
}
QVariantList QmlPlayerBridge::captureFrameRateOptions() const {
    // Common rates only unless displaying all available frame rates is on (captureVisibleFrameRates).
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
    if(impl_->captureResolutionChoice.empty()){emit notice(tr("Choose a resolution first"),true);return;}
    if(impl_->captureRateChoice==wide)return;
    if(!source::captureRateSample(impl_->captureFormatList,impl_->captureResolutionChoice,wide)){
        emit notice(tr("This capture card does not offer this format. Choose a supported resolution, frame rate and pixel format."),true);return;
    }
    const auto* sample=source::captureRateSample(impl_->captureFormatList,impl_->captureResolutionChoice,wide);
    impl_->captureRateChoice=source::captureFrameRateGroupId(*sample);impl_->captureFormatKey.clear();
    if(!impl_->persistCaptureSelection(true))emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
    emit captureChanged();
}
QVariantList QmlPlayerBridge::capturePixelOptions() const {
    return impl_->captureList(impl_->capturePixelCache, impl_->captureResolutionChoice, impl_->captureRateChoice, [this] {
        return captureChoiceList(source::capturePixelOptions(impl_->captureFormatList, source::captureRateSample(impl_->captureFormatList,impl_->captureResolutionChoice,impl_->captureRateChoice)));
    });
}
QString QmlPlayerBridge::capturePixelId() const {
    const auto* format = source::selectCapturePixelFormat(impl_->captureFormatList,impl_->captureResolutionChoice,impl_->captureRateChoice,impl_->captureFormatKey);
    return format ? utf8Of(format->key) : QString();
}
void QmlPlayerBridge::setCapturePixelId(const QString& id) {
    const auto key = wideOf(id);
    if(impl_->captureResolutionChoice.empty()){emit notice(tr("Choose a resolution first"),true);return;}
    if(!source::selectCapturePixelFormat(impl_->captureFormatList,impl_->captureResolutionChoice,impl_->captureRateChoice,key)){
        impl_->captureFormatKey=key;
        impl_->captureStatus=tr("This capture card does not offer this format. Choose a supported resolution, frame rate and pixel format.");
        emit notice(impl_->captureStatus,true);emit captureChanged();return;
    }
    setCaptureFormatKey(id);
}
QVariantList QmlPlayerBridge::captureAudioInputs() const {
    QVariantList out{QVariantMap{{"id", source::kCaptureAudioDisabled}, {"label", tr("No audio input")}}};
    if(impl_->captureAudioMissing)out<<QVariantMap{{"id",-4},{"label",tr("Previous audio input is disconnected")},{"disabled",true}};
    if (const auto audio = source::CaptureCardSource::recommendCaptureAudio(
            impl_->captureDevice, impl_->captureVideo, impl_->captureAudio)) {
        const auto target = *audio < 0 ? tr("Video device's own audio (detected)")
            : QStringLiteral("[%1] %2").arg(
                impl_->captureAudio[size_t(*audio)].wasapi ? QStringLiteral("WASAPI") : QStringLiteral("DirectShow"),
                utf8Of(impl_->captureAudio[size_t(*audio)].name));
        out << QVariantMap{{"id", kMatchElgatoAudio}, {"label", tr("Auto") + QStringLiteral(" · ") + target}};
    }
    for (const auto& d : impl_->captureVideo) {
        if (d.path != impl_->captureDevice) continue;
        out << QVariantMap{{"id", source::kCaptureAudioFromVideoDevice},
                           {"label", d.hasEmbeddedAudio ? tr("Video device's own audio (detected)") : tr("Try the video device's own audio")}};
        if (source::isGc573CaptureDevice(d.path))
            out << QVariantMap{{"id", source::kCaptureAudioGc573Lpcm}, {"label", QStringLiteral("GC573 HDMI LPCM 7.1")}, {"pcmOnly", true}};
    }
    for (size_t i = 0; i < impl_->captureAudio.size(); ++i) {
        const auto& device = impl_->captureAudio[i];
        const auto label = device.virtualSpeaker ? tr("Veyra Virtual Speaker · %1").arg(utf8Of(device.name))
            : QStringLiteral("[%1] %2").arg(device.wasapi ? QStringLiteral("WASAPI") : QStringLiteral("DirectShow"), utf8Of(device.name));
        out << QVariantMap{{"id", int(i)}, {"label", label}};
    }
    return out;
}
QString QmlPlayerBridge::captureAudioInputStatus() const {
    const auto& audio = impl_->snapshot.captureAudio;
    if (!audio.error.empty()) return uiText(audio.error);
    if (!audio.inputChannels) return {};
    const auto channels = tr("%1 channels").arg(audio.inputChannels);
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
    // Connect and start (field report 2026-10-01: picked, closed, and it was gone next time).
    if(!impl_->persistCaptureSelection())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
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
    QVariantList options{QVariantMap{{"id", QStringLiteral("0")}, {"label", tr("Auto")}}};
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
    if (!impl_->persistCaptureSelection()) emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"), true);
    emit captureChanged();
}
int QmlPlayerBridge::captureColorSpace() const { return int(source::captureColorSpace(impl_->captureColor)); }
void QmlPlayerBridge::setCaptureColorSpace(int value) {
    if (value < 0 || value > 3) return;
    impl_->captureColor = source::captureColorOverride(unsigned(value), source::captureColorRange(impl_->captureColor));
    if(!impl_->persistCaptureSelection())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
    emit captureChanged();
}
int QmlPlayerBridge::captureColorRange() const { return int(source::captureColorRange(impl_->captureColor)); }
void QmlPlayerBridge::setCaptureColorRange(int value) {
    if (value < 0 || value > 2) return;
    impl_->captureColor = source::captureColorOverride(source::captureColorSpace(impl_->captureColor), unsigned(value));
    if(!impl_->persistCaptureSelection())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
    emit captureChanged();
}
double QmlPlayerBridge::captureRequestedFps() const { return impl_->captureFps; }
void QmlPlayerBridge::setCaptureRequestedFps(double value) {
    if (!source::validCaptureFrameRate(value)) { emit notice(tr("Enter a capture frame rate from 1 to 1000 (decimals allowed), or 0 for the device default"), true); return; }
    if (impl_->captureFps == value) return;
    impl_->captureFps = value;
    // Saved as soon as it is typed, as the audio choice is (field report 2026-10-01: the
    // new rate was lost unless another option was changed before closing).
    if(!impl_->persistCaptureSelection())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
    veyra::log::info("capture-ui", std::format("requested fps={}", value));
    emit captureChanged();
}
int QmlPlayerBridge::captureAudioIngress() const { return int(settings().captureAudio); }
void QmlPlayerBridge::setCaptureAudioIngress(int value) {
    if (value < 0 || value > 2) return;
    auto s = settings(); s.captureAudio = static_cast<engine::CaptureAudioIngress>(value);
    if(impl_->commit(std::move(s))){impl_->prefs["captureAudioIngress"]=value;if(!impl_->savePrefs())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);}
    emit settingsChanged();
}
int QmlPlayerBridge::captureBufferMode() const { return int(settings().captureBuffer); }
void QmlPlayerBridge::setCaptureBufferMode(int value) {
    if (value < 0 || value > 2) return;
    auto s = settings(); s.captureBuffer = static_cast<source::CaptureBufferMode>(value);
    if(impl_->commit(std::move(s))){impl_->prefs["captureBufferMode"]=value;if(!impl_->savePrefs())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);}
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
    if (captureQueryBusy() || i.captureDevice.empty()) { emit notice(tr("Select a device and wait for the query to finish"), true); return false; }
    if (i.openingSource || (i.snapshot.capture && !i.engine.idle())) { emit notice(tr("Wait for the connection to finish, then disconnect capture before opening driver settings"), true); return false; }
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
        return tr("Magewell runtime LibMWCapture.dll not found (it should be in the app's runtime\\magewell folder, or install the Magewell driver/SDK)");
    return veyra::ui::i18n::text(source::magewell::statusText());
}
bool QmlPlayerBridge::captureVirtualAudioInstalled() const { return false; }
static bool captureVirtualAudioRemovalBlockedBy(const engine::PlayerSnapshot& snapshot) {
    return snapshot.transport == engine::TransportState::Opening ||
           snapshot.transport == engine::TransportState::Stopping ||
           (snapshot.capture && snapshot.running);
}
bool QmlPlayerBridge::captureVirtualAudioRemovalBlocked() const {
    return impl_->openingSource || captureVirtualAudioRemovalBlockedBy(impl_->snapshot);
}
bool QmlPlayerBridge::captureVirtualAudioBusy() const { return false; }
void QmlPlayerBridge::setupCaptureVirtualAudio(bool) { veyra::log::info("capture-audio", "audio removed from this fork"); }
void QmlPlayerBridge::openCaptureWindowsListen() { veyra::log::info("capture-audio", "audio removed from this fork"); }
void QmlPlayerBridge::openCaptureVirtualAudioVendor() { veyra::log::info("capture-audio", "audio removed from this fork"); }

void QmlPlayerBridge::refreshCaptureDevices() {
    if (impl_->captureDriverSettingsOpen) return;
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
    i.captureStatus = kind == 0 ? tr("Looking up capture devices… playback continues") : tr("Reading the formats the device supports…");
    const auto preferred=kind==2?i.capturePrefs.formatKey:
        kind==3&&!i.captureDriverFormatKey.empty()?i.captureDriverFormatKey:i.captureFormatKey;
    const auto requested=kind==4?i.captureRequestedResolution:
        preferred.empty()&&wideOf(i.prefs.value("captureDraftDevice").toString())==device?
            wideOf(i.prefs.value("captureDraftResolution").toString()):std::wstring{};
    // A DirectShow enumeration can fail to return. A packaged task owns
    // only its argument values, and its future does not join on UI teardown.
    std::packaged_task<Impl::CaptureQuery()> query([kind, device, preferred, requested, startupFullscreen] {
        Impl::CaptureQuery q; q.kind = kind; q.device = device;q.requestedResolution=requested;
        q.startupFullscreen = startupFullscreen;
        const auto initialized=CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if(FAILED(initialized)){q.info.code=initialized;q.info.stage=L"COM initialization";return q;}
        try {
            if (kind == 0 || kind == 2) {
                q.video = source::CaptureCardSource::deviceDetails(false, false);
                q.audio = captureAudioDeviceDetails();
                if (kind == 0) q.virtualAudioInstalled = false;
            }
            if (kind != 0) {
                q.formats = source::CaptureCardSource::formatsByPath(device,&q.info,preferred,requested);
            }
        } catch (...) {q.info.code=E_FAIL;q.info.stage=L"Capture capability exception";}
        CoUninitialize();
        return q;
    });
    i.captureQuery = query.get_future();
    try {
        std::thread(std::move(query)).detach();
    } catch (const std::system_error& error) {
        i.captureBusy = false;
        i.captureStatus = tr("Could not open the video; see diagnostics");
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
            i.captureStatus = tr("The capture device scan timed out. Close other apps using the capture card. Restart Veyra if the driver stays unresponsive.");
            log::warn("capture-query", std::format("driver query deadline exceeded kind={} elapsedMs=12000",i.captureQueryKind));
            emit captureChanged();
        }
        return;
    }
    auto q = i.captureQuery.get();
    const bool timedOut = std::exchange(i.captureQueryTimedOut, false);
    i.captureBusy = false;
    if (i.captureNextQuery) {
        auto next = std::move(*i.captureNextQuery);
        i.captureNextQuery.reset();
        if (!next.startupFullscreen || i.startupFullscreen.awaitingSession())
            queryCapture(next.kind, std::move(next.device), next.startupFullscreen);
        else emit captureChanged();
        return;
    }
    if (q.startupFullscreen && !i.startupFullscreen.awaitingSession()) { emit captureChanged(); return; }
    if(FAILED(q.info.code)&&q.formats.empty()){
        if(q.kind!=0&&q.device!=i.captureDevice){emit captureChanged();return;}
        if(q.kind!=0&&q.kind!=4){i.captureFormatList.clear();++i.captureFormatGeneration;i.captureResolutionChoice.clear();i.captureRateChoice.clear();}
        i.captureStatus=tr("Could not read capture formats (%1, 0x%2). %3")
            .arg(utf8Of(q.info.stage), QString::number(quint32(q.info.code),16).toUpper().rightJustified(8,QLatin1Char('0')),
                 uiText(source::captureFailureAdvice(q.info.code)));
        emit notice(i.captureStatus,true);emit captureChanged();return;
    }
    if (q.kind == 0 || q.kind == 2) {
        i.captureVideo = std::move(q.video);
        i.captureAudio = std::move(q.audio);
        if (q.kind == 0) i.captureVirtualAudioInstalled = q.virtualAudioInstalled;
        i.captureListed = true;
    }
    // The remembered rate and audio input, matched against the inputs listed now. Both the
    // panel (kind 0) and resume (kind 2) need it: the resume path skipped it and connected
    // without sound until the panel was opened once (field report 2026-10-02).
    const auto restoreRememberedAudio = [&i] {
        i.restoreCaptureForm();
    };
    if (q.kind == 2 && q.device == i.capturePrefs.videoPath) {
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
        i.captureStatus = i.captureVideo.empty() ? tr("No capture device found. Connect one and click Refresh.")
                        : pick.empty() ? tr("The last capture device is not connected. Plug it back in and refresh, or choose another device.") : QString();
        if (!pick.empty()) {
            i.captureDevice.clear();
            setCaptureDeviceId(utf8Of(pick));
            if (pick == i.capturePrefs.videoPath) restoreRememberedAudio();
        }else{setCaptureDeviceId({});if(native)i.captureStatus=tr("Select a native BMD device. If none is listed, install Desktop Video. Multiple devices are never selected by guesswork.");}
        emit captureChanged();
        return;
    }
    if (q.device != i.captureDevice) { emit captureChanged(); return; }   // stale answer
    if(q.kind==4&&!source::captureResolutionSample(q.formats,q.requestedResolution)){
        i.captureStatus=tr("The driver does not offer this resolution, or its size violates granularity. The previous selection was kept.");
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
        if(!i.persistCaptureSelection(true))emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
    }
    if(!i.captureFormatKey.empty()&&!i.persistCaptureSelection())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
    i.captureStatus = i.captureFormatList.empty() ? tr("The driver provided no readable video formats. Check the device and driver, then refresh.")
                    : i.captureFormatKey.empty() ? (!i.capturePrefs.formatKey.empty()?tr("This capture card does not offer this format. Choose a supported resolution, frame rate and pixel format."):tr("Choose a resolution first, then a frame rate and pixel format supported at that resolution."))
                    : q.kind == 3 ? tr("Driver settings are closed. Check the selected format and device frame rate before connecting.")
                    : source::decklink::isPath(i.captureDevice) ? tr("Native capture first verifies a valid signal. Select the matching HDMI/SDI connector and use Auto when supported. Driver keeps the current driver input.")
                    : captureBlackmagicDevice() ? tr("Choose a format that matches the input signal. The driver default is not a detected signal format.")
                    : tr("Uses the current enhancement settings once connected. Format and audio changes need a reconnect.");
    if(q.info.partial)i.captureStatus=tr("Some capture capabilities could not be read (%1, 0x%2). The list may be incomplete; refresh to retry.")
        .arg(utf8Of(q.info.stage),QString::number(quint32(q.info.code),16).rightJustified(8,QLatin1Char('0')));
    veyra::log::info("capture-ui", std::format("formats={} selected={} raw={} rejected={} partial={} fallback={}", i.captureFormatList.size(), !i.captureFormatKey.empty(),q.info.advertised,q.info.rejected,q.info.partial,q.info.fallback));
    emit captureChanged();
    if (q.kind == 2 && !timedOut) {
        if (i.captureFormatKey.empty()) emit notice(tr("The last capture format is not available; choose again in the capture card panel"), true);
        else startCaptureSession(q.startupFullscreen);
    }
}
bool QmlPlayerBridge::startCaptureSession() { return startCaptureSession(false); }

bool QmlPlayerBridge::startCaptureSession(bool startupFullscreen) {
    if (!acceptSourceRequest(startupFullscreen)) return false;
    auto& i = *impl_;
    if (i.captureQueryTimedOut) { emit notice(i.captureStatus, true); return false; }
    if (captureQueryBusy()) { emit notice(tr("Wait for the device query or driver settings to finish"), true); return false; }
    int device = -1;
    for (size_t k = 0; k < i.captureVideo.size(); ++k) if (i.captureVideo[k].path == i.captureDevice) device = int(k);
    const auto* format = source::selectCapturePixelFormat(i.captureFormatList,i.captureResolutionChoice,i.captureRateChoice,i.captureFormatKey);
    if(source::decklink::isPath(i.captureDevice)!=i.prefBool("blackmagicNativeCapture",false)&&captureBlackmagicDevice()){
        emit notice(tr("Capture interface changed. Refresh and reselect the device and format."),true);return false;
    }
    if(device<0){emit notice(tr("Choose a capture device and format first"),true);return false;}
    if(!format){emit notice(i.captureFormatKey.empty()&&i.capturePrefs.formatKey.empty()?tr("Choose a resolution and pixel format first"):tr("This capture card does not offer this format. Choose a supported resolution, frame rate and pixel format."),true);return false;}
    if(!format->supported){emit notice(tr("The device offers this format, but this player cannot handle its size or pixel layout. Choose another format"),true);return false;}
    if(i.captureAudioMissing){emit notice(tr("The previous audio input is disconnected. Reconnect it or select another audio input."),true);return false;}
    const int audio = source::kCaptureAudioDisabled;
    const auto path = source::CaptureCardSource::makeCapturePath(unsigned(device), i.captureVideo[size_t(device)], format->index, audio,
                                                                 nullptr, i.captureColor, i.captureFps, format->key, 0);
    if (path.empty()) { emit notice(tr("Could not build the capture connection parameters"), true); return false; }
    if(!i.persistCaptureSelection())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);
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
    // PS5 controller control once the capture card is live instead.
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
    openAfterLivePage(screen ? tr("Starting screen capture…") : tr("Opening the capture device · %1").arg(utf8Of(label)), [this, uri, startupFullscreen] {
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
    if(impl_->commit(std::move(s))){impl_->prefs["captureForceSdr"]=value;if(!impl_->savePrefs())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);}
    emit settingsChanged();
}
bool QmlPlayerBridge::captureFlipVertical() const { return settings().captureFlipVertical; }
void QmlPlayerBridge::setCaptureFlipVertical(bool value) {
    auto s = settings();
    if (s.captureFlipVertical == value) return;
    s.captureFlipVertical = value;
    if(impl_->commit(std::move(s))){impl_->prefs["captureFlipVertical"]=value;if(!impl_->savePrefs())emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"),true);}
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
            const QString desktop = !target.desktopNumber ? tr("Other desktop")
                : name.isEmpty() ? tr("Desktop %1").arg(target.desktopNumber)
                : tr("Desktop %1 · %2").arg(target.desktopNumber).arg(name);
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
        if (!ok || n < low || n > high) { emit notice(tr("Value out of range"), true); return false; }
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
    if (target == impl_->screenList.end()) { emit notice(tr("Choose a capture target first"), true); return false; }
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
        emit notice(tr("The crop is outside the picture"),true);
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
    if (id.isEmpty()) return tr("No target selected");
    for (const auto& item : screenTargets()) {
        if (item.toMap().value(QStringLiteral("id")).toString() == id)
            return item.toMap().value(QStringLiteral("label")).toString();
    }
    return tr("The target is no longer valid");
}
void QmlPlayerBridge::refreshCaptureTargets() {
    const int kind = screenOptions().value("kind").toInt();
    impl_->screenList = source::ScreenCaptureSource::targets(kind == 1 ? source::ScreenTargetKind::Monitor : source::ScreenTargetKind::Window);
    bool stillThere = false;
    for (const auto& t : impl_->screenList) stillThere = stillThere || QString::number(t.handle) == impl_->screenTarget;
    if (!stillThere) impl_->screenTarget = impl_->screenList.empty() ? QString() : QString::number(impl_->screenList.front().handle);
    emit captureChanged();
}

// --- One-click adaptation ----------------------------------------------------------------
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
    case source::CaptureAdaptTier::Entry1080p60: tierLabel = tr("Entry class: up to 1080p60 / 2K30 (e.g. MS2131)"); break;
    case source::CaptureAdaptTier::Usb5G: tierLabel = tr("5G class: 4K30 / 2K60"); break;
    case source::CaptureAdaptTier::Usb10G: tierLabel = tr("10G class: 4K60"); break;
    case source::CaptureAdaptTier::Flagship: tierLabel = tr("Flagship: 4K60 in every format (PCIe / 20G)"); break;
    case source::CaptureAdaptTier::Unknown: tierLabel = tr("Recommended from the formats this card actually supports"); break;
    }
    out["tierLabel"] = tierLabel;
    QString displayLabel = display.width ? QStringLiteral("%1 × %2").arg(display.width).arg(display.height) : tr("Unknown resolution");
    if (display.refreshHz > 1) displayLabel += QStringLiteral(" · %1 Hz").arg(qRound(display.refreshHz));
    displayLabel += QStringLiteral(" · ") + (!display.hdrKnown ? tr("HDR state unknown") : display.hdr ? tr("Windows HDR on") : tr("Windows HDR off"));
    out["display"] = QVariantMap{{"width", int(display.width)}, {"height", int(display.height)}, {"refreshHz", display.refreshHz},
                                 {"hdr", display.hdr}, {"hdrKnown", display.hdrKnown}, {"label", displayLabel}};
    auto contentLabel = [this](int rate) {
        switch (rate) {
        case 0: return tr("Duplicates: off (every frame kept)");
        case 5: return tr("Duplicates: 60→30 (smart compatible)");
        case 6: return tr("Duplicates: fixed 60→30");
        default: return tr("Duplicates: detect frame rate automatically");
        }
    };
    QVariantList plans;
    for (const auto& p : result.plans) {
        const auto& f = *p.format;
        QString title, note;
        QStringList tags;
        tags << (p.latency == 0 ? tr("low latency") : p.latency == 1 ? tr("medium latency") : tr("High latency"));
        if (p.id == "low-latency") {
            title = tr("low latency");
            note = f.fps > 47 && f.fps < 62 && (gameType == source::CaptureAdaptGame::Stable30 || gameType == source::CaptureAdaptGame::Unstable30)
                ? tr("Captured at 60 fps; a 30 fps game is de-duplicated back to 30, which has lower latency than capturing at 30")
                : tr("Uncompressed: the lowest capture-to-display latency");
        } else if (p.id == "hdr") {
            title = tr("HDR picture");
            tags << tr("HDR · PQ set automatically");
            if (p.pixel.chroma == source::CaptureAdaptChroma::Yuv422) tags << QStringLiteral("4:2:2 10-bit");
            note = p.available ? tr("10-bit HDR (prefers Y210/P210 4:2:2). Sets color directly to HDR · PQ to prevent washed-out picture")
                               : tr("Windows HDR is off for this monitor: turn on Settings → System → Display → Use HDR first, then pick this plan");
        } else if (p.id == "supersample-4k") {
            title = tr("4K Supersampled");
            tags << tr("4K Supersample");
            note = tr("Even on a 1440p/1080p monitor, capturing at 4K and downscaling yields sharper edges and finer detail, giving you more headroom");
        } else if (p.id == "native") {
            title = tr("Native resolution");
            note = tr("Keeps the monitor’s native sharpness, but captures at 30 fps only, with somewhat higher latency than the 60 fps plans");
        } else if (p.id == "rgb") {
            title = tr("High-spec SDR");
            tags << QStringLiteral("RGB 4:4:4");
            note = tr("RGB has no chroma subsampling, so text and thin lines are sharper; it uses more bandwidth and GPU time");
        } else if (p.id == "high-refresh") {
            title = tr("High refresh rate");
            note = tr("For console 120 fps modes: game, console and monitor all need 120 Hz");
        } else if (p.id == "light") {
            title = tr("Low load");
            note = tr("2K capture: the enhancement and frame generation after it cost the GPU about half of what 4K does");
        } else if (p.id == "mjpeg") {
            title = tr("Compressed only");
            note = tr("This card only offers a compressed format (MJPEG) here: it has to be decoded, with worse latency and quality than uncompressed formats");
        }
        if (p.recommended) tags.prepend(tr("Recommended"));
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
    if (captureQueryBusy()) { emit notice(tr("The capture card is still being queried; please wait"), true); return false; }
    const auto* format = source::selectCaptureFormat(impl_->captureFormatList, -1, wideOf(key));
    if (!format) { emit notice(tr("This capture card does not offer this format. Choose a supported resolution, frame rate and pixel format."), true); return false; }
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
    if (!impl_->persistCaptureSelection()) emit notice(tr("Could not save capture settings. Check that the configuration folder is writable"), true);
    setContentRate(contentRate);
    veyra::log::info("capture-auto-adapt", std::format("applied key={} colorSpace={} contentRate={} audioChoice={} autoAudio={} monitor=1",
        std::string(key.toUtf8().constData()), colorSpace, contentRate, impl_->captureAudioChoice, autoPickedAudio));
    emit captureChanged();
    emit notice(autoPickedAudio
        ? tr("Auto-adapt plan applied (capture audio matched & local monitoring enabled). Click \"Connect & Start\".")
        : tr("Auto-adapt plan applied (local audio monitoring enabled). Click \"Connect & Start\"."), false);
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
        emit notice(tr("Failed to save HLG auto-detection setting; please check whether the config directory is writable"), true);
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
