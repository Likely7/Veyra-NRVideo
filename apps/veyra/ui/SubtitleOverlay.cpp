#include "SubtitleOverlay.h"
namespace veyra::ui {
namespace {
LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    return DefWindowProcW(hwnd, msg, w, l);
}
}
HWND createSubtitleOverlay(HWND parent) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"VeyraProtectionOverlay";
    RegisterClassW(&wc);
    return CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, wc.lpszClassName, L"",
        WS_CHILD, 0, 0, 1, 1, parent, nullptr, wc.hInstance, nullptr);
}
void updateSubtitleOverlay(HWND, const std::vector<SubtitleLine>&, const SubtitleView&) {}
}
