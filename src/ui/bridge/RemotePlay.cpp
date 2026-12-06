// QML bridge: RemotePlay responsibilities.
#include "../QmlPlayerBridge_p.h"

namespace veyra::ui {
// --- PS5 Remote Play (P4-e) ---------------------------------------------------
namespace {
constexpr uint32_t kPs5Bitrates[] = {5000, 10000, 15000, 20000, 30000, 50000, 80000, 100000};
}
QVariantMap QmlPlayerBridge::ps5() const {
    QVariantMap out = impl_->ps5Form;
    out["status"] = impl_->ps5Status;
    out["busy"] = impl_->ps5Busy;
    out["profile"] = QString::fromStdWString(impl_->ps5Profile);
    out["available"] = false;
    out["canEndStream"] = false;
    out["canStandby"] = false;
    out["ending"] = false;
    out["endMessage"] = QString();
    return out;
}
QVariantList QmlPlayerBridge::ps5Profiles() const { return impl_->ps5ProfileList; }
QObject* QmlPlayerBridge::psnModel() const {
    return nullptr;
}

bool QmlPlayerBridge::ps5VideoActive() const {
    const auto& snapshot = impl_->snapshot;
    return snapshot.remotePlay && snapshot.running && !snapshot.failed &&
           snapshot.transport != engine::TransportState::Stopping;
}

QVariantMap QmlPlayerBridge::ps5StreamStatistics() const {
    return {};
}

// --- PC streaming (Moonlight / Sunshine) -----------------------------------------------------------
QObject* QmlPlayerBridge::moonlightModel() const {
    return nullptr;
}
bool QmlPlayerBridge::moonlightCaptured() const {
    return false;
}
bool QmlPlayerBridge::moonlightStatsVisible() const {
    return impl_->streamStatsVisible;
}
void QmlPlayerBridge::setMoonlightStatsVisible(bool visible) {
    if (impl_->streamStatsVisible == visible) return;
    impl_->streamStatsVisible = visible;
    emit moonlightUiChanged();
}
void QmlPlayerBridge::openMoonlightDialog() { emit navigate(QStringLiteral("moonlight")); }

// --- Xbox home streaming (unofficial) ------------------------------------------------------------------
QObject* QmlPlayerBridge::xboxModel() const {
    return nullptr;
}
void QmlPlayerBridge::openXboxDialog() { emit navigate(QStringLiteral("xbox")); }
void QmlPlayerBridge::xboxDisconnect() {
}
QVariantMap QmlPlayerBridge::xboxControl() const {
    QVariantMap out;
    return out;
}
bool QmlPlayerBridge::xboxControlV2() const {
    return false;
}
bool QmlPlayerBridge::resyncXboxGamepad() {
    return false;
}
uint64_t QmlPlayerBridge::xboxInputTarget() const {
    return 0;
}
bool QmlPlayerBridge::xboxCaptureKeyboard() {
    return false;
}
void QmlPlayerBridge::xboxControlSet(const QString& key, const QVariant& value) {
    (void)key;
    (void)value;
}

void QmlPlayerBridge::tickXbox() {}

QObject* QmlPlayerBridge::ps5Input() const {
    return nullptr;
}

uint64_t QmlPlayerBridge::ps5InputTarget() const {
    return 0;
}

bool QmlPlayerBridge::ps5CaptureKeyboard() {
    return false;
}

void QmlPlayerBridge::moonlightCapture(bool on) {
    (void)on;
}

void QmlPlayerBridge::moonlightDisconnect() {
}

void QmlPlayerBridge::tickMoonlight() {}
void QmlPlayerBridge::ps5Load() {
    impl_->ps5Status = tr("This version does not include the PS5 Remote Play component.");
    emit ps5Changed();
}
bool QmlPlayerBridge::ps5Set(const QString& key, const QVariant& value) {
    static const QHash<QString, std::pair<int, int>> ranges{{"quality", {0, 3}}, {"codec", {0, 2}}, {"bitrate", {0, 7}}, {"decode", {0, 2}}, {"sampling", {0, 1}}};
    if (ranges.contains(key)) {
        bool ok = false; const int n = value.toInt(&ok); const auto [low, high] = ranges.value(key);
        if (!ok || n < low || n > high) return false;
        impl_->ps5Form[key] = n;
    } else if (key == QLatin1String("viewOnly") || key == QLatin1String("mic")) impl_->ps5Form[key] = value.toBool();
    else if (key == QLatin1String("connection")) {
        const auto mode = value.toString();
        if (mode != QLatin1String("local") && mode != QLatin1String("psn")) return false;
        impl_->ps5Form[key] = mode;
        impl_->ps5Status.clear();
    } else if (key == QLatin1String("psnDuid")) {
        const auto id = value.toString().toLower();
        if (id.size() != 64 || !std::all_of(id.begin(), id.end(), [](QChar c) {
                return (c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('a') && c <= QLatin1Char('f'));
            })) return false;
        impl_->ps5Form[key] = id;
    }
    else if (key == QLatin1String("host") || key == QLatin1String("account")) impl_->ps5Form[key] = value.toString().trimmed();
    else return false;
    emit ps5Changed();
    return true;
}
void QmlPlayerBridge::ps5SelectProfile(const QString& id) {
    Q_UNUSED(id);
}
// One worker at a time, as the 1.4.4 panel; results are picked up in tickPs5().
#define VEYRA_PS5_LAUNCH(body) \
    do { if (impl_->ps5Busy) return; if (impl_->ps5Worker.joinable()) impl_->ps5Worker.join(); \
         impl_->ps5Busy = true; impl_->ps5Done = false; impl_->ps5Status = tr("Processing… you can cancel at any time"); emit ps5Changed(); \
         impl_->ps5Worker = std::jthread([this, fn = std::move(body)](std::stop_token stop) mutable { \
             Impl::Ps5Outcome result; \
             try { result = fn(stop); } catch (...) { result.message = L"The operation failed; check the network, input and free disk space."; } \
             { std::lock_guard lock(impl_->ps5Mutex); impl_->ps5Outcome = std::move(result); } impl_->ps5Done = true; }); } while (0)
void QmlPlayerBridge::ps5Scan() {
}
void QmlPlayerBridge::ps5Pair(const QString& pinText) {
    Q_UNUSED(pinText);
}
bool QmlPlayerBridge::ps5Connect() { return ps5Connect(false); }

bool QmlPlayerBridge::ps5Connect(bool startupFullscreen) {
    if (!acceptSourceRequest(startupFullscreen)) return false;
    return false;
}
void QmlPlayerBridge::ps5Wake() {
}
void QmlPlayerBridge::ps5Forget() {
}
void QmlPlayerBridge::ps5OpenAccountChecker() {
    // Opens Veyra's own guide to getting the Account ID through Sony's sign-in
    // (chiaki-ng). Never a third-party lookup site: those ask for the NPSSO session cookie.
    // Fixed public URL; no account IDs, pairing credentials or login tokens leave Veyra.
    const bool opened=QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/Likely7/Veyra-NRVideo/blob/main/docs/PSN_ACCOUNT_ID.md")));
    impl_->ps5Status=opened
        ? tr("Copy the PSN Account ID from the website into the pairing field, then enter the console’s 8-digit pairing code.")
        : tr("Could not open the browser; check the default browser setting.");
    emit ps5Changed();
}
QVariantMap QmlPlayerBridge::ps5LoginPrompt() const {
    const auto& prompt=impl_->ps5Prompt;
    if(!prompt.requestId)return {};
    return {{"requestId",QString::number(qulonglong(prompt.requestId))},
            {"incorrect",prompt.incorrect},{"pending",prompt.pending},
            {"submitFailed",prompt.submitFailed},{"controlOnly",impl_->ps5PromptControlOnly}};
}
bool QmlPlayerBridge::ps5SendLoginPin(const QString& requestId,const QString& pin) {
    (void)requestId;(void)pin;
    return false;
}
bool QmlPlayerBridge::ps5SubmitLoginPin(const QString& pin,const QString& requestId) {
    return ps5SendLoginPin(requestId, pin);
}
bool QmlPlayerBridge::ps5CancelLoginPin(const QString& requestId) {
    (void)requestId;
    return false;
}
bool QmlPlayerBridge::ps5EndStream(bool standby) {
    (void)standby;
    return false;
}
void QmlPlayerBridge::ps5ToggleMicMute() {
}
void QmlPlayerBridge::ps5Cancel() {
    const auto& s = impl_->snapshot;
    const bool pending = impl_->openingSource && impl_->ps5OpenGen == impl_->liveOpenGen;
    const bool active = s.remotePlay && (s.running || s.transport == engine::TransportState::Opening || s.transport == engine::TransportState::Stopping);
    // Also invalidate a deferred open waiting for the Home-page animation.
    if (pending || active) { stopPlayback(); return; }
    if (impl_->ps5Busy && impl_->ps5Worker.joinable()) { impl_->ps5Worker.request_stop(); return; }
}
void QmlPlayerBridge::ps5Calibrate() {
}
void QmlPlayerBridge::tickPs5() {
    auto& i = *impl_;
    bool changed = false;
    bool pairSaved = false;
    if (i.ps5Busy && i.ps5Done.load()) {
        if (i.ps5Worker.joinable()) i.ps5Worker.join();
        i.ps5Busy = false;
        Impl::Ps5Outcome r; { std::lock_guard lock(i.ps5Mutex); r = std::move(i.ps5Outcome); }
        i.ps5Status = veyra::ui::i18n::text(r.message);
        changed = true;
    }
    if (changed) emit ps5Changed();
    if (pairSaved) emit ps5PairSaved();
    tickPs5Control();
}

// --- PS5 controller control (capture card dialog) ----------------------------------------
QVariantMap QmlPlayerBridge::ps5Control() const {
    QVariantMap out = impl_->ps5ControlState;
    if (!out.contains(QStringLiteral("state"))) out[QStringLiteral("state")] = QStringLiteral("off");
    out[QStringLiteral("available")] = false;
    out[QStringLiteral("enabled")] = impl_->prefBool("ps5CaptureControl", false);
    out[QStringLiteral("background")] = impl_->prefBool("ps5ControlBackground", false);
    return out;
}
// liveKind is "ps5", "screen", "moonlight" or "xbox" for those sources; a file
// leaves it alone but does not set snapshot.capture.
bool QmlPlayerBridge::captureCardLive() const {
    const auto& s = impl_->snapshot;
    // Not while Stopping: after disconnect the run keeps `running` until it has torn
    // down, and the tick would start PS5 controller controls again in that window.
    const bool playing = s.running && !s.image && !s.remotePlay &&
                         (s.transport == engine::TransportState::Playing || s.transport == engine::TransportState::Paused);
    // Tests only: any playing source stands in for the capture card (no card needed).
    if (playing && qEnvironmentVariableIsSet("VEYRA_TEST_PS5_CONTROL_ANY_SOURCE")) return true;
    return playing && s.capture && impl_->liveKind == QLatin1String("capture");
}
void QmlPlayerBridge::ps5ControlSet(const QString& key, const QVariant& value) {
    static const QHash<QString, QString> keys{{QStringLiteral("enabled"), QStringLiteral("ps5CaptureControl")},
                                              {QStringLiteral("background"), QStringLiteral("ps5ControlBackground")}};
    if (!keys.contains(key)) return;
    const bool on = value.toBool();
    const auto previous = impl_->prefs;
    impl_->prefs[keys.value(key)] = on;
    if (!impl_->savePrefs()) { impl_->prefs = previous; emit notice(tr("PS5 controller control setting could not be saved"), true); emit ps5ControlChanged(); return; }
    veyra::log::info("remoteplay-control", std::format("ui {}={}", key.toStdString(), on));
    if (key == QLatin1String("enabled")) {
        impl_->ps5ControlPinCanceledSession = 0;
        impl_->ps5ControlNoPair = false;
        if (!on) stopPs5Control();
        else if (captureCardLive()) startPs5Control(false);
        tickPs5Control(true);
    }
    emit ps5ControlChanged();
}
void QmlPlayerBridge::ps5ControlRestart() {
    impl_->ps5ControlPinCanceledSession = 0;
    if (impl_->prefBool("ps5CaptureControl", false) && captureCardLive()) startPs5Control(true);
}
void QmlPlayerBridge::startPs5Control(bool restart) {
    (void)restart;
}
void QmlPlayerBridge::stopPs5Control() {
}
void QmlPlayerBridge::tickPs5Control(bool force) {
    (void)force;
}

// --- ps5 dialog --------------------------------------------------------------
QString QmlPlayerBridge::remotePlayHost() const { return impl_->remotePlayHost; }
void QmlPlayerBridge::setRemotePlayHost(const QString& value) {
    impl_->remotePlayHost = value;
    emit settingsChanged();
}
QString QmlPlayerBridge::remotePlayPin() const { return impl_->remotePlayPin; }
void QmlPlayerBridge::setRemotePlayPin(const QString& value) {
    // Held only until the connect command runs; it is never written to the session
    // file, and the engine keeps PSN credentials encrypted in the user data
    // directory rather than here.
    impl_->remotePlayPin = value;
    emit settingsChanged();
}



} // namespace veyra::ui
