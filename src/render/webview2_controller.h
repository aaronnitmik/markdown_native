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

// MDN: audit fix 2026-12-28 (P0), renamed 2026-12-28 (review-flash-2, item 1)
// — fired when the webview became unavailable: the ASYNCHRONOUS part of the
// init chain failed (environment/controller completion returned a failed
// HRESULT, the host page failed to load, CreateCoreWebView2Controller failed
// synchronously) OR a FATAL WebView2 process exited (browser process; render
// process). Named "failed", not "init failed": a post-boot death is not an
// init failure. Without this the panel keeps g_webviewReady=true while no
// webview exists: the fallback surface stops painting and no retry ever
// happens — an empty panel until N++ restarts (AGENTS.md §10).
// postBoot is true when the host page had already booted (runtime death of a
// working preview); the panel uses it to ignore a PRE-boot alarm that lost
// the race against a successful page load.
// Runs on the UI thread (WebView2 delivers completions there).
void setWebview2FailedCallback(
    std::function<void(const std::string& reason, bool postBoot)> onFailed);

// MDN: audit fix (review-flash-2, item 3) — current lifecycle generation.
// Async failure notifications carry it (kWebviewUnavailableMsg wParam): a
// late message from a webview that was already destroyed (panel retry,
// shutdown) must not tear down the new webview. Incremented by
// destroyWebview2().
unsigned webview2LifecycleGeneration();

// Releases the controller/environment (NPPN_SHUTDOWN).
void destroyWebview2();

// MDN: panel registration for the controller layer (called before init).
void setPanelHandleForController(HWND handle, std::wstring hostDir, bool darkTheme);

} // namespace mn::render
