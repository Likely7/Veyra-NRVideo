// Format badge window implementation.
#include "veyra/media/FormatBadgeWindow.h"

#include "veyra/Log.h"

// gdiplus.h needs IStream and PROPID, which objidl.h declares.
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

#pragma comment(lib, "gdiplus.lib")

namespace veyra::media {
namespace {

constexpr wchar_t kClassName[] = L"VeyraFormatBadge";

LRESULT CALLBACK badgeProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCHITTEST) return HTTRANSPARENT;   // clicks belong to the picture
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void ensureClass() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSW wc{};
    wc.lpfnWndProc = badgeProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    wc.hCursor = nullptr;
    wc.hbrBackground = nullptr;
    RegisterClassW(&wc);
    registered = true;
}

bool ensureGdiplus() {
    static ULONG_PTR token = 0;
    static bool started = false;
    if (started) return token != 0;
    started = true;
    Gdiplus::GdiplusStartupInput input;
    return Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok && token != 0;
}

} // namespace

bool FormatBadgeWindow::create(HWND parent) {
    if (!parent || !IsWindow(parent)) return false;
    if (hwnd_ && IsWindow(hwnd_) && GetParent(hwnd_) == parent) return true;
    destroy();
    ensureClass();
    // Created hidden; shown only for the brief startup badge window and destroyed on hide()
    // so no permanent WS_EX_LAYERED child HWND lingers on the video surface to block DWM Direct Flip.
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
                            kClassName, L"", WS_CHILD,
                            0, 0, 1, 1, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd_) {
        log::warn("format-badge", std::format("overlay creation failed err={}", GetLastError()));
        return false;
    }
    return true;
}

void FormatBadgeWindow::destroy() {
    releaseSurface();
    if (hwnd_) {
        if (IsWindow(hwnd_)) DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    visible_ = false;
}

bool FormatBadgeWindow::ensureSurface(int width, int height) {
    if (memory_ && width == width_ && height == height_) return true;
    releaseSurface();
    width_ = width;
    height_ = height;
    if (width_ <= 0 || height_ <= 0) return false;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = width_;
    bi.bmiHeader.biHeight = -height_;   // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    memory_ = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    if (!memory_) return false;
    bitmap_ = CreateDIBSection(memory_, &bi, DIB_RGB_COLORS, &bits_, nullptr, 0);
    if (!bitmap_ || !bits_) { releaseSurface(); return false; }
    previous_ = SelectObject(memory_, bitmap_);
    return true;
}

void FormatBadgeWindow::releaseSurface() {
    if (memory_) {
        SelectObject(memory_, previous_);
        if (bitmap_) DeleteObject(bitmap_);
        DeleteDC(memory_);
    }
    memory_ = nullptr;
    bitmap_ = nullptr;
    bits_ = nullptr;
    previous_ = nullptr;
    width_ = height_ = 0;
}

void FormatBadgeWindow::pushToWindow() {
    if (!hwnd_ || !memory_) return;
    HDC screen = GetDC(nullptr);
    if (!screen) return;
    SIZE dimensions{width_, height_};
    POINT origin{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    const BOOL ok = UpdateLayeredWindow(hwnd_, screen, nullptr, &dimensions, memory_,
                                        &origin, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
    if (!ok) log::warn("format-badge", std::format("UpdateLayeredWindow failed err={}", GetLastError()));
}

void FormatBadgeWindow::show(HWND parent, const std::wstring& title, const std::wstring& detail) {
    // The parent may have been destroyed (switching the video source will rebuild the video window), and drawing again at this time will be to an invalid one.
    // A picture is attached to the window, and the measured value is 0xC0000005.
    // The parent may already be gone (switching sources rebuilds the video window);
    // painting into it then is a use-after-free (measured 0xC0000005).
    if (!parent || !IsWindow(parent)) return;
    if (hwnd_ && (!IsWindow(hwnd_) || GetParent(hwnd_) != parent)) destroy();
    if (!hwnd_ && !create(parent)) return;
    RECT client{};
    if (!GetClientRect(parent, &client)) return;
    const int clientW = client.right - client.left;
    const int clientH = client.bottom - client.top;
    if (clientW <= 0 || clientH <= 0) { hide(); return; }
    if (!ensureGdiplus()) { hide(); return; }

    // The safe area: far enough from the edge that a 16:9 letterbox on a taller
    // window still leaves the badge on the picture.
    const float margin = std::max(18.0f, float(clientW) * 0.02f);
    Gdiplus::Font titleFont(L"Microsoft YaHei", std::max(15.0f, float(clientH) * 0.026f),
                            Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font detailFont(L"Microsoft YaHei", std::max(11.0f, float(clientH) * 0.018f),
                             Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::StringFormat format;
    format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    Gdiplus::RectF titleBox{}, detailBox{};
    {
        HDC screen = GetDC(nullptr);
        if (!screen) { hide(); return; }
        {
            Gdiplus::Graphics measure(screen);
            measure.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            measure.MeasureString(title.c_str(), -1, &titleFont, Gdiplus::PointF(0, 0), &format, &titleBox);
            if (!detail.empty())
                measure.MeasureString(detail.c_str(), -1, &detailFont, Gdiplus::PointF(0, 0), &format, &detailBox);
        }
        ReleaseDC(nullptr, screen);
    }
    const float paddingX = margin * 0.6f, paddingY = margin * 0.4f;
    const float gap = detail.empty() ? 0.0f : detailBox.Height * 0.35f;
    const float boxWidth = std::max(titleBox.Width, detailBox.Width) + paddingX * 2.0f;
    const float boxHeight = titleBox.Height + gap + detailBox.Height + paddingY * 2.0f;
    const int posX = std::clamp(int(std::lround(margin)), 0, std::max(0, clientW - 1));
    const int posY = std::clamp(int(std::lround(margin)), 0, std::max(0, clientH - 1));
    const int badgeW = std::clamp(int(std::ceil(boxWidth)) + 4, 1, std::max(1, clientW - posX));
    const int badgeH = std::clamp(int(std::ceil(boxHeight)) + 4, 1, std::max(1, clientH - posY));
    if (badgeW < 8 || badgeH < 8) { hide(); return; }
    // Allocate only the tight badge bounding box instead of a full-screen 4K DIB.
    if (!ensureSurface(badgeW, badgeH)) { hide(); return; }
    std::memset(bits_, 0, size_t(width_) * size_t(height_) * 4);
    {
        Gdiplus::Graphics graphics(memory_);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        const float drawW = std::min(boxWidth, float(badgeW) - 2.0f);
        const float drawH = std::min(boxHeight, float(badgeH) - 2.0f);
        const float radius = std::min(paddingY * 1.6f, drawH * 0.35f);
        const float r = std::clamp(radius, 1.0f, std::max(1.0f, std::min(drawW, drawH) * 0.45f));
        Gdiplus::GraphicsPath path;
        const float x = 1.0f, y = 1.0f;
        path.AddArc(x, y, r * 2, r * 2, 180, 90);
        path.AddArc(x + drawW - r * 2, y, r * 2, r * 2, 270, 90);
        path.AddArc(x + drawW - r * 2, y + drawH - r * 2, r * 2, r * 2, 0, 90);
        path.AddArc(x, y + drawH - r * 2, r * 2, r * 2, 90, 90);
        path.CloseFigure();
        Gdiplus::SolidBrush background(Gdiplus::Color(150, 8, 10, 16));
        Gdiplus::Pen border(Gdiplus::Color(90, 255, 255, 255), 1.0f);
        graphics.FillPath(&background, &path);
        graphics.DrawPath(&border, &path);
        Gdiplus::SolidBrush titleBrush(Gdiplus::Color(240, 255, 255, 255));
        graphics.DrawString(title.c_str(), -1, &titleFont,
                            Gdiplus::PointF(x + paddingX, y + paddingY), &format, &titleBrush);
        if (!detail.empty()) {
            Gdiplus::SolidBrush detailBrush(Gdiplus::Color(190, 210, 214, 224));
            graphics.DrawString(detail.c_str(), -1, &detailFont,
                                Gdiplus::PointF(x + paddingX, y + paddingY + titleBox.Height + gap),
                                &format, &detailBrush);
        }
    }
    SetWindowPos(hwnd_, HWND_TOP, posX, posY, badgeW, badgeH, SWP_NOACTIVATE);
    pushToWindow();
    if (!visible_) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        visible_ = true;
    }
}

void FormatBadgeWindow::hide() {
    // Destroy the layered child window and free its DIB once the startup badge expires,
    // so fullscreen DWM Hardware Independent Flip is never obstructed by a lingering child HWND.
    destroy();
}

} // namespace veyra::media
