// MarkdownNative — DPI helpers (§10/§13: physical px constants must scale).
// Same dynamic-resolution pattern as highlight/fold_controller.cpp: no
// Win10-only static import, GetDpiForWindow from user32 when present,
// GetDeviceCaps fallback, 96 baseline.
#pragma once

#include <windows.h>

namespace mn::utils {

// DPI of `hwnd`'s monitor (USER_DEFAULT_SCREEN_DPI on any failure).
UINT windowDpi(HWND hwnd);

// Scale a 96-DPI design value to the window's current DPI.
int scaleForDpi(int value96, HWND hwnd);

} // namespace mn::utils
