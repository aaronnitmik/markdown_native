// MarkdownNative — WebView2 preview controller interface (M1).
// Implemented only when MDN_HAS_WEBVIEW2 is defined (vendored SDK headers);
// preview_panel.cpp falls back to the static surface otherwise.
#pragma once

#include <windows.h>

#include <functional>
#include <string>

namespace mn::render {

// Creates the WebView2 environment + controller for the panel window.
// onMessage receives raw JSON strings posted from JS (WebMessageReceived).
// Returns false when the loader DLL or the runtime is unavailable.
bool initWebview2(HWND parent, bool darkTheme,
                  std::function<void(const std::string&)> onMessage);

// Keeps the WebView2 bounds in sync with the panel size.
void resizeWebview2(int width, int height);

// Posts a JSON message to the preview page (PostWebMessageAsJson).
void postJsonToPreview(const std::string& json);

// True when the WebView2 core is created and can receive messages.
bool isWebview2Ready();

// MDN: backlog P1.4 — opens the native Windows print dialog for the page
// (ICoreWebView2_16::ShowPrintUI with COREWEBVIEW2_PRINT_DIALOG_KIND_SYSTEM).
// Returns false when WebView2 is not ready or the runtime predates the API
// (ICoreWebView2_16 requires WebView2 Runtime 1.0.1518+ / SDK 1.0.1466+).
bool showPrintUI();

// MDN: callback fired once the host page finished loading (the JS core is
// booted and listening). Set before initWebview2; the C++ side flushes its
// pending setContent after this.
void setWebview2PageReadyCallback(std::function<void()> onReady);

// Releases the controller/environment (NPPN_SHUTDOWN).
void destroyWebview2();

// MDN: panel registration for the controller layer (called before init).
void setPanelHandleForController(HWND handle, std::wstring hostDir, bool darkTheme);

} // namespace mn::render
