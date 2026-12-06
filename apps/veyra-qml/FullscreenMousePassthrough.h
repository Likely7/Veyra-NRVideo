#pragma once

#include <QAbstractNativeEventFilter>
#include <QByteArray>
#include <QCoreApplication>
#include <QPointer>
#include <QString>
#include <QWindow>

#include <windows.h>

// The Qt window owns the native video child. Use the Windows layered-window
// input policy via Qt; HTTRANSPARENT alone only forwards within one thread.
class FullscreenMousePassthrough final : public QObject, private QAbstractNativeEventFilter {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
public:
    explicit FullscreenMousePassthrough(QCoreApplication& app) : app_(app) {
        app_.installNativeEventFilter(this);
    }
    ~FullscreenMousePassthrough() override {
        unregisterKeys();
        app_.removeNativeEventFilter(this);
    }

    bool active() const { return !window_.isNull(); }

    Q_INVOKABLE QString start(QWindow* window) {
        if (active() || !window || window->visibility() != QWindow::FullScreen) return {};

        // Ctrl+Esc may be owned by the Windows shell. Always reserve a known
        // alternative before making the UI unreachable by mouse.
        if (!RegisterHotKey(nullptr, kFallback, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, VK_F10))
            return {};
        fallbackRegistered_ = true;
        primaryRegistered_ = RegisterHotKey(nullptr, kPrimary, MOD_CONTROL | MOD_NOREPEAT, VK_ESCAPE) != FALSE;

        const auto flags = window->flags();
        window->setFlags(flags | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus |
                         Qt::WindowStaysOnTopHint);
        constexpr LONG_PTR requiredStyles = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST;
        const auto hwnd = reinterpret_cast<HWND>(window->winId());
        if (window->visibility() != QWindow::FullScreen ||
            (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & requiredStyles) != requiredStyles) {
            window->setFlags(flags);
            unregisterKeys();
            return {};
        }

        savedFlags_ = flags;
        window_ = window;
        visibilityConnection_ = connect(window, &QWindow::visibilityChanged, this, [this](QWindow::Visibility v) {
            // Restore on a forced fullscreen exit (e.g. monitor removal), not
            // merely because the game takes focus or the overlay is minimised.
            if (v == QWindow::Windowed || v == QWindow::Maximized) stop();
        });
        destructionConnection_ = connect(window, &QObject::destroyed, this, [this] { stop(); });
        emit activeChanged();
        return primaryRegistered_ ? QStringLiteral("Ctrl+Esc / Ctrl+Shift+F10")
                                  : QStringLiteral("Ctrl+Shift+F10");
    }

signals:
    void activeChanged();

private:
    static constexpr int kPrimary = 0x5641;
    static constexpr int kFallback = 0x5642;

    void unregisterKeys() {
        if (primaryRegistered_) UnregisterHotKey(nullptr, kPrimary);
        if (fallbackRegistered_) UnregisterHotKey(nullptr, kFallback);
        primaryRegistered_ = fallbackRegistered_ = false;
    }

    void stop() {
        disconnect(visibilityConnection_);
        disconnect(destructionConnection_);
        if (auto* window = window_.data()) window->setFlags(savedFlags_);
        window_.clear();
        unregisterKeys();
        emit activeChanged();
    }

    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override {
        if (type != "windows_dispatcher_MSG" && type != "windows_generic_MSG") return false;
        const auto* msg = static_cast<const MSG*>(message);
        if (!active() || msg->hwnd || msg->message != WM_HOTKEY ||
            !((primaryRegistered_ && msg->wParam == kPrimary) ||
              (fallbackRegistered_ && msg->wParam == kFallback))) return false;
        stop();
        if (result) *result = 0;
        return true;
    }

    QCoreApplication& app_;
    QPointer<QWindow> window_;
    Qt::WindowFlags savedFlags_;
    QMetaObject::Connection visibilityConnection_, destructionConnection_;
    bool fallbackRegistered_ = false, primaryRegistered_ = false;
};
