// MarkdownNative — WebView2 preview controller (M1).
// Creates the CoreWebView2Environment/Controller for the panel window,
// navigates to the vendored host page and wires the JSON message protocol
// via PostWebMessageAsJson / WebMessageReceived.
//
// MDN: built only when MDN_HAS_WEBVIEW2 is defined (vendored SDK headers).
// The whole translation unit is a no-op without it: preview_panel.cpp guards
// initWebview2() with the same macro and falls back to the static surface.
#ifdef MDN_HAS_WEBVIEW2

#include "render/webview2_controller.h"

#include <windows.h>
// MDN: WRL::Callback lives in <wrl/event.h> (not in <wrl/client.h>).
#include <wrl/client.h>
#include <wrl/event.h>

#include <functional>
#include <string>

#include "WebView2.h"
#include "npp/npp_plugin_api.h"
#include "utils/log.h"
#include "utils/str.h"
#include "webview2_loader.h"

namespace mn::render {

// MDN: forward declarations within the namespace (handlers reference them).
void createControllerForPanel();
void webview2PageReady();
HWND previewWindowHandle();
std::wstring hostPageDirectory();
bool panelDarkTheme();
void setPanelHandleForController(HWND handle, std::wstring hostDir);

namespace {

using Microsoft::WRL::ComPtr;

// MDN: resolved at runtime from WebView2Loader.dll (webview2_loader.h).
using PFN_CreateCoreWebView2EnvironmentWithOptions = HRESULT(STDMETHODCALLTYPE*)(
    PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);

PFN_CreateCoreWebView2EnvironmentWithOptions g_createEnvironment = nullptr;

bool g_environmentInitPending = false;
ComPtr<ICoreWebView2Environment> g_environment;
ComPtr<ICoreWebView2Controller> g_controller;
ComPtr<ICoreWebView2> g_webview;

// JS→C++ message handler (set by preview_panel.cpp).
std::function<void(const std::string&)> g_messageHandler;

// MDN: minimal COM handler classes. AddRef/Release are no-ops (static
// lifetime, single-threaded UI usage) — same pattern as the WebView2 samples.
class EnvironmentCompletedHandler final
    : public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (ppv == nullptr) return E_POINTER;
        if (riid == __uuidof(IUnknown) ||
            riid == __uuidof(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler)) {
            *ppv = static_cast<void*>(this);
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }

    HRESULT STDMETHODCALLTYPE Invoke(HRESULT errorCode, ICoreWebView2Environment* env) override {
        g_environmentInitPending = false;
        if (FAILED(errorCode) || env == nullptr) {
            utils::Log::error("WebView2 environment creation failed (hr=" +
                              std::to_string(static_cast<long>(errorCode)) + ")");
            return S_OK;
        }
        g_environment = env;
        createControllerForPanel();
        return S_OK;
    }
};

// MDN: controller completed → wire events, navigate.
class ControllerCompletedHandler final
    : public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (ppv == nullptr) return E_POINTER;
        if (riid == __uuidof(IUnknown) ||
            riid == __uuidof(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler)) {
            *ppv = static_cast<void*>(this);
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }

    HRESULT STDMETHODCALLTYPE Invoke(HRESULT errorCode, ICoreWebView2Controller* controller) override {
        if (FAILED(errorCode) || controller == nullptr) {
            utils::Log::error("WebView2 controller creation failed (hr=" +
                              std::to_string(static_cast<long>(errorCode)) + ")");
            return S_OK;
        }
        g_controller = controller;
        controller->get_CoreWebView2(&g_webview);
        if (g_webview == nullptr) {
            utils::Log::error("get_CoreWebView2 returned null");
            return S_OK;
        }

        // Register the WebMessageReceived handler.
        // MDN: the JS side posts STRINGS (JSON.stringify'd objects) via
        // chrome.webview.postMessage(json). For a string message
        // get_WebMessageAsJson returns the string JSON-ENCODED as a whole
        // (quotes escaped — observed live: "{\"type\":...}" with literal
        // backslashes), which broke the naive substring parsing downstream.
        // TryGetWebMessageAsString returns the string as-is; fall back to
        // the JSON form only when the message is not a string.
        EventRegistrationToken token{};
        g_webview->add_WebMessageReceived(
            Microsoft::WRL::Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                    LPWSTR str = nullptr;
                    if (SUCCEEDED(args->TryGetWebMessageAsString(&str)) && str != nullptr) {
                        if (g_messageHandler) {
                            g_messageHandler(utils::wideToUtf8(str));
                        }
                        CoTaskMemFree(str);
                        return S_OK;
                    }
                    LPWSTR json = nullptr;
                    if (SUCCEEDED(args->get_WebMessageAsJson(&json)) && json != nullptr) {
                        if (g_messageHandler) {
                            g_messageHandler(utils::wideToUtf8(json));
                        }
                        CoTaskMemFree(json);
                    }
                    return S_OK;
                })
                .Get(),
            &token);

        // Block external windows: no popups from preview.
        EventRegistrationToken navToken{};
        g_webview->add_NewWindowRequested(
            Microsoft::WRL::Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                    BOOL handled = FALSE;
                    args->get_Handled(&handled);
                    if (!handled) args->put_Handled(TRUE);
                    return S_OK;
                })
                .Get(),
            &navToken);

        // MDN: track page readiness — messages posted before the page boots
        // are lost (no JS listener yet). The C++ side flushes its pending
        // content when onWebview2PageReady fires.
        EventRegistrationToken navCompletedToken{};
        g_webview->add_NavigationCompleted(
            Microsoft::WRL::Callback<ICoreWebView2NavigationCompletedEventHandler>(
                [](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                    webview2PageReady();
                    return S_OK;
                })
                .Get(),
            &navCompletedToken);

        // Navigate to the host page. Theme arrives via WebMessage after boot
        // (no query string: file:// URLs with a query may fail to resolve).
        // MDN: Navigate expects a URI, not a filesystem path — a bare
        // "C:\...\index.html" was treated as a relative URL and failed to
        // load the bundle (the preview stayed blank in WebView2). Percent-
        // encode the leading slash shape and use the file:/// scheme.
        std::wstring page = hostPageDirectory() + L"\\index.html";
        std::wstring uri;
        uri.reserve(page.size() + 16);
        for (const wchar_t c : page) {
            if (c == L'\\') uri += L'/';
            else if (c == L' ') uri += L"%20";
            else uri += c;
        }
        if (uri.rfind(L"file:///", 0) != 0) {
            if (uri.size() >= 2 && uri[1] == L':') {
                uri = L"file:///" + uri;
            } else {
                uri = L"file://" + uri;
            }
        }
        g_webview->Navigate(uri.c_str());

        // MDN: the panel may already be sized — controller creation is async,
        // so apply the current client rect now (WM_SIZE only fires on changes).
        const HWND panel = previewWindowHandle();
        if (panel != nullptr) {
            RECT rc{};
            if (GetClientRect(panel, &rc)) {
                g_controller->put_Bounds(rc);
            }
        }
        utils::Log::info("WebView2 controller created; navigating to host page");
        return S_OK;
    }
};

EnvironmentCompletedHandler g_environmentHandler;
ControllerCompletedHandler g_controllerHandler;

// MDN: the panel layer stores its handle + host page dir here before init.
HWND g_panelHandle = nullptr;
std::wstring g_hostPageDir;
bool g_panelDark = false;
std::function<void()> g_pageReadyCallback;

} // namespace

// MDN: called from the NavigationCompleted handler — the JS core is booted.
void webview2PageReady() {
    if (g_pageReadyCallback) {
        g_pageReadyCallback();
    }
}

HWND previewWindowHandle() { return g_panelHandle; }
std::wstring hostPageDirectory() { return g_hostPageDir; }
bool panelDarkTheme() { return g_panelDark; }

void setPanelHandleForController(HWND handle, std::wstring hostDir, bool darkTheme) {
    g_panelHandle = handle;
    g_hostPageDir = std::move(hostDir);
    g_panelDark = darkTheme;
}

void createControllerForPanel() {
    HWND parent = previewWindowHandle();
    if (parent == nullptr || g_environment == nullptr) {
        utils::Log::error("controller creation requested without environment/panel");
        return;
    }
    const HRESULT hr = g_environment->CreateCoreWebView2Controller(
        parent, &g_controllerHandler);
    if (FAILED(hr)) {
        utils::Log::error("CreateCoreWebView2Controller failed");
    }
}

bool initWebview2(HWND /*parent*/, bool darkTheme, std::function<void(const std::string&)> onMessage) {
    // MDN: the parent HWND arrives via setPanelHandleForController (stored in
    // g_panelHandle) because controller creation is deferred to the
    // environment-completed callback.
    // MDN: environment creation is ASYNCHRONOUS; g_webview is still null on
    // the second call, so guard by the in-flight environment flag too (a
    // double init created two environments/controllers and leaked one).
    if (g_webview != nullptr || g_environmentInitPending) return true;

    if (g_createEnvironment == nullptr) {
        HMODULE loader = webview2LoaderModule();
        if (loader == nullptr) return false;
        g_createEnvironment = reinterpret_cast<PFN_CreateCoreWebView2EnvironmentWithOptions>(
            GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions"));
        if (g_createEnvironment == nullptr) return false;
    }

    g_messageHandler = std::move(onMessage);
    g_panelDark = darkTheme;
    // MDN: explicit user data folder in the plugin config dir. The default
    // (next to the host exe) is unwritable under Program Files — the whole
    // environment creation fails with E_ACCESSDENIED there.
    // Use the directory returned by NPPM_GETPLUGINSCONFIGDIR.
    std::wstring userDataFolder = npp::pluginConfigDir() + L"\\WebView2";
    CreateDirectoryW(npp::pluginConfigDir().c_str(), nullptr);
    CreateDirectoryW(userDataFolder.c_str(), nullptr);
    g_environmentInitPending = true;
    const HRESULT hr = g_createEnvironment(nullptr, userDataFolder.c_str(), nullptr, &g_environmentHandler);
    if (FAILED(hr)) {
        g_environmentInitPending = false;
        utils::Log::error("CreateCoreWebView2EnvironmentWithOptions failed");
        return false;
    }
    return true;
}

void resizeWebview2(int width, int height) {
    if (g_controller == nullptr) return;
    RECT bounds{0, 0, width, height};
    g_controller->put_Bounds(bounds);
}

void postJsonToPreview(const std::string& json) {
    if (g_webview == nullptr) return;
    const std::wstring wide = utils::utf8ToWide(json);
    g_webview->PostWebMessageAsJson(wide.c_str());
}

bool isWebview2Ready() {
    return g_webview != nullptr;
}

void setWebview2PageReadyCallback(std::function<void()> onReady) {
    g_pageReadyCallback = std::move(onReady);
}

void destroyWebview2() {
    if (g_controller != nullptr) {
        g_controller->Close();
        g_controller.Reset();
    }
    g_webview.Reset();
    g_environment.Reset();
    g_environmentInitPending = false;
    g_panelHandle = nullptr;
    g_messageHandler = nullptr;
}

} // namespace mn::render

#endif // MDN_HAS_WEBVIEW2

