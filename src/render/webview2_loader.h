// MarkdownNative — dynamic WebView2Loader loader.
// The loader DLL is NOT linked statically: we resolve
// CreateCoreWebView2EnvironmentWithOptions at runtime from WebView2Loader.dll
// located next to our plugin DLL.
#pragma once

#include <windows.h>

#include <string>

// Minimal declarations copied from the WebView2 SDK headers so that the
// plugin builds even when only the loader DLL (not the SDK headers) is
// vendored. When MDN_HAS_WEBVIEW2 is defined the real SDK headers are used.

#ifndef MDN_HAS_WEBVIEW2

// IUnknown-based forward declarations (COM ABI, always C++).
struct ICoreWebView2;
struct ICoreWebView2Environment;
struct ICoreWebView2Controller;
struct ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler;
struct ICoreWebView2CreateCoreWebView2ControllerCompletedHandler;

#endif // MDN_HAS_WEBVIEW2

namespace mn::render {

// Result of trying to load the WebView2 loader DLL.
enum class LoaderResult {
    Ok,
    DllNotFound,        // WebView2Loader.dll missing next to the plugin
    RuntimeNotFound,    // loader present but no WebView2 runtime installed
    SymbolNotFound,     // export missing (unexpected loader version)
};

// Loads WebView2Loader.dll from the plugin directory. Thread-safe; call once.
LoaderResult loadWebView2Loader();

// MDN: module handle after a successful loadWebView2Loader (null before).
HMODULE webview2LoaderModule();

// Directory containing MarkdownNative.dll (the plugin install dir).
std::wstring pluginDllDirectory();

// Module handle of MarkdownNative.dll itself (for window class registration).
HMODULE pluginModuleHandle();

} // namespace mn::render
