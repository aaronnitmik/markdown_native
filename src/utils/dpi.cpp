// MarkdownNative — DPI helpers implementation (see utils/dpi.h).
#include "utils/dpi.h"

namespace mn::utils {
namespace {

// Dynamic GetDpiForWindow resolution: keep no Win10-only static import, the
// same way N++'s DPIManagerV2 loads it from user32.dll.
using FnGetDpiForWindow = UINT(WINAPI*)(HWND);
FnGetDpiForWindow g_getDpiForWindow = nullptr;
bool g_dpiResolved = false;

void resolveDpiApi() {
    if (g_dpiResolved) {
        return;
    }
    g_dpiResolved = true;
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        g_getDpiForWindow =
            reinterpret_cast<FnGetDpiForWindow>(reinterpret_cast<void*>(
                GetProcAddress(user32, "GetDpiForWindow")));
    }
}

} // namespace

UINT windowDpi(HWND hwnd) {
    resolveDpiApi();
    UINT dpi = 0;
    if (g_getDpiForWindow != nullptr && hwnd != nullptr) {
        dpi = g_getDpiForWindow(hwnd);
    }
    if (dpi == 0) {
        const HDC dc = GetDC(nullptr);
        if (dc != nullptr) {
            dpi = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
            ReleaseDC(nullptr, dc);
        }
    }
    if (dpi == 0) {
        dpi = USER_DEFAULT_SCREEN_DPI;
    }
    return dpi;
}

int scaleForDpi(int value96, HWND hwnd) {
    return MulDiv(value96, static_cast<int>(windowDpi(hwnd)),
                  USER_DEFAULT_SCREEN_DPI);
}

} // namespace mn::utils
