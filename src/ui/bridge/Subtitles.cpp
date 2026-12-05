#include "../QmlPlayerBridge_p.h"
#include <QDesktopServices>
#include <QDir>
#include <QUrl>

namespace veyra::ui {
void ensureGdiplus() {
    static ULONG_PTR token = 0;
    if (token) return;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) token = 0;
}
void QmlPlayerBridge::refreshSubtitles(const std::wstring&, const std::wstring&) {}
void QmlPlayerBridge::requestSubtitleScan(const std::wstring&, const std::wstring&) {}
void QmlPlayerBridge::tickSubtitles() {}
bool QmlPlayerBridge::gameSubEnabled() const { return false; }
QString QmlPlayerBridge::gameSubStatus() const { return {}; }
QString QmlPlayerBridge::gameSubDatabaseName() const { return {}; }
QString QmlPlayerBridge::gameSubDirectory() const { return {}; }
bool QmlPlayerBridge::openGameSubDirectory() const { return false; }
int QmlPlayerBridge::gameSubOffsetMs() const { return 0; }
void QmlPlayerBridge::setGameSubOffsetMs(int) {}
int QmlPlayerBridge::gameSubDisplayMode() const { return 0; }
void QmlPlayerBridge::setGameSubDisplayMode(int) {}
void QmlPlayerBridge::setGameSubEnabled(bool) {}
void QmlPlayerBridge::suspendGameSub() {}
void QmlPlayerBridge::drawSubtitleOverlay() {}
QVariantList QmlPlayerBridge::subtitleTracks() const { return {}; }
int QmlPlayerBridge::subtitlePrimary() const { return -1; }
void QmlPlayerBridge::setSubtitlePrimary(int) {}
int QmlPlayerBridge::subtitleSecondary() const { return -1; }
void QmlPlayerBridge::setSubtitleSecondary(int) {}
int QmlPlayerBridge::subtitleOffsetMs() const { return 0; }
void QmlPlayerBridge::setSubtitleOffsetMs(int) {}
QString QmlPlayerBridge::subtitleStatus() const { return {}; }
bool QmlPlayerBridge::subtitleAligning() const { return false; }
QString QmlPlayerBridge::subtitleText() const { return {}; }
int QmlPlayerBridge::subtitleBottomInset() const { return impl_->subBottomInset; }
void QmlPlayerBridge::setSubtitleBottomInset(int value) {
    if (impl_->subBottomInset == value) return;
    impl_->subBottomInset = value;
    emit subtitlesChanged();
}
void QmlPlayerBridge::loadSubtitleDialog() {}
bool QmlPlayerBridge::loadSubtitleFile(const QString&) { return false; }
void QmlPlayerBridge::nudgeSubtitle(int) {}
void QmlPlayerBridge::cycleSubtitle(bool) {}
void QmlPlayerBridge::toggleSubtitles() {}
void QmlPlayerBridge::autoAlignSubtitle() {}

void QmlPlayerBridge::attachVideoWindow(qulonglong nativeHandle) {
    impl_->videoWindow = reinterpret_cast<HWND>(nativeHandle);
}

void QmlPlayerBridge::setPreOpenHook(std::function<void()> hook) {
    impl_->preOpen = std::move(hook);
}

QString QmlPlayerBridge::appName() const { return QStringLiteral("Veyra"); }
QString QmlPlayerBridge::version() const { return QStringLiteral(VEYRA_DISPLAY_VERSION); }

int QmlPlayerBridge::audioSyncMode() const { return int(settings().audioSync); }
void QmlPlayerBridge::setAudioSyncMode(int value) {
    if (value < 0 || value > 2) return;
    auto s = settings();
    if (int(s.audioSync) == value) return;
    s.audioSync = static_cast<engine::AudioSyncMode>(value);
    if (!impl_->commit(std::move(s))) return;
    impl_->prefs[QStringLiteral("audioSync")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "sound sync mode not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::audioSyncLive() const {
    const auto& s = impl_->snapshot;
    return s.running && (s.capture || s.remotePlay);
}
double QmlPlayerBridge::audioCompensationMs() const {
    return audioSyncLive() ? impl_->snapshot.captureAudio.compensationMs : 0.0;
}
}
