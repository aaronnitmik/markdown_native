// MarkdownNative — WebView2 preview controller (M1).
// Creates the CoreWebView2Environment/Controller for the panel window,
// navigates to the vendored host page and wires the JSON message protocol
// via PostWebMessageAsJson / WebMessageReceived.
// MDN: built only when MDN_HAS_WEBVIEW2 is defined (vendored SDK headers).
// The whole translation unit is a no-op without it: preview_panel.cpp guards
// initWebview2() with the same macro and falls back to the static surface.
#ifdef MDN_HAS_WEBVIEW2

#include "render/webview2_controller.h"

#include <windows.h>
// MDN: WRL::Callback lives in <wrl/event.h> (not in <wrl/client.h>).
#include <wrl/client.h>
#include <wrl/event.h>

#include <cstdio>
#include <functional>
#include <string>
#include <string_view>

#include "WebView2.h"
#include "WebView2EnvironmentOptions.h" // MDN: CoreWebView2EnvironmentOptions (WRL class)
#include "npp/npp_plugin_api.h"
#include "render/button_bar.h"
#include "render/external_launch.h"
#include "render/reader_window.h"
#include "settings/settings_store.h"
#include "utils/log.h"
#include "utils/str.h"
#include "utils/url_safety.h"
#include "webview2_loader.h"

namespace mn::render {

// MDN: forward declarations within the namespace (handlers reference them).
void createControllerForPanel();
void webview2PageReady(unsigned issued);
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
// MDN: environment options for the in-flight environment creation
// (smooth-scrolling browser switch). Kept alive in a ComPtr because
// environment creation is ASYNCHRONOUS — a stack object could die before
// WebView2 finished reading it; cleared together with the environment.
ComPtr<CoreWebView2EnvironmentOptions> g_environmentOptions;

// MDN: audit fix — lifecycle generation token. Environment and controller
// creation are ASYNCHRONOUS: a completion callback can arrive after the panel
// was torn down (NPPN_SHUTDOWN → destroyWebview2) and would otherwise write
// stale state into the globals (or navigate a dead HWND). Every async issue
// captures the generation AT REGISTRATION and destroyWebview2() bumps it; a
// callback from a stale generation only logs and returns.
// MDN: audit fix (review-flash-2, items 3/5) — the per-attempt callbacks
// (environment/controller completion) and the per-webview event handlers
// (WebMessageReceived, NavigationCompleted, ProcessFailed) capture `issued`
// at registration; reading a global that a newer attempt overwrote let the
// FIRST attempt's completion pass as "current". All WebView2 callbacks arrive
// on the UI thread that created the environment, so a plain counter has no
// data race.
unsigned g_lifecycleGeneration = 0;

// JS→C++ message handler (set by preview_panel.cpp).
std::function<void(const std::string&)> g_messageHandler;

// MDN: §10 Reader mode — fired from the AcceleratorKeyPressed handler when
// the user pressed Esc while the webview had focus. The panel leaves reader
// mode on Esc (AGENTS.md §10). Try/catch: runs inside a WebView2 COM callback
// where an escaping exception would cross the COM boundary.
std::function<void()> g_escapeCallback;

void notifyEscapePressed() {
    try {
        if (g_escapeCallback) {
            g_escapeCallback();
        }
    } catch (...) {
        utils::Log::error("escape callback threw - swallowed");
    }
}

// MDN: audit fix (review-flash-2, items 1-2) — panel notification that the
// webview is unavailable (asynchronous init failure or a fatal process
// exit). The bool (postBoot) tells the panel whether the page had booted when
// the failure fired: a stale PRE-boot alarm is ignored if the page booted
// meanwhile, a post-boot death always tears the webview down. See
// setWebview2FailedCallback in the header.
std::function<void(const std::string& reason, bool postBoot)> g_webviewFailedCallback;

// MDN: backlog P1.10 — the ONLY URIs the preview WebView2 may load: the host
// page itself (navigation lock) and files inside the preview directory
// (resource lock). Both are computed from setPanelHandleForController's host
// dir before the first Navigate.
std::wstring g_internalPageUri;
std::wstring g_internalDirUri;

// MDN: audit fix 2026-12-28 (P0) — true once the host page booted in the
// CURRENT lifecycle (webview2PageReady fired). ProcessFailed reports it to
// the panel (post-boot flag) and destroyWebview2() clears it BEFORE closing
// the controller.
bool g_webviewReadyGlobal = false;

// MDN: audit fix (review-flash-2, items 1-2) — notifies the panel that the
// webview is unavailable: the asynchronous init chain died (environment/
// controller completion failed, the host page failed to navigate, the
// controller could not be created) or a fatal process exited. Guarded by
// try/catch: this runs inside a WebView2 COM callback where an escaping
// exception would cross the COM boundary.
void notifyWebviewFailed(const std::string& reason, bool postBoot) {
    try {
        if (g_webviewFailedCallback) {
            g_webviewFailedCallback(reason, postBoot);
        }
    } catch (...) {
        utils::Log::error("webview-failed callback threw - swallowed");
    }
}

// MDN: audit fix #2 (early ready) — navigationId of the host page Navigate()
// call, recorded by the NavigationStarting handler; NavigationCompleted for
// any other navigation (the initial about:blank) must not boot the pipeline.
UINT64 g_hostPageNavId = 0;

// MDN: converts a filesystem path to a file:/// URI, percent-encoding
// characters that are not URI-safe (spaces AND the reserved/delimiter set
// `# % ? ` ` [ ] { } ^` — audit fix: a folder named `C#` or a file with `?`
// or `%` used to truncate/mangle the URI: `#` cut a fragment, `?` opened
// a query, `%%` sequences were decoded by the WebView and broke the path).
// Non-ASCII rides through as UTF-16 — WebView2 accepts it in URIs.
std::wstring toFileUri(const std::wstring& path) {
    std::wstring uri;
    uri.reserve(path.size() + 16);
    for (const wchar_t c : path) {
        if (c == L'\\') {
            uri += L'/';
        } else if (c == L' ' || c == L'#' || c == L'%' || c == L'?' ||
                   c == L'`' || c == L'[' || c == L']' || c == L'{' ||
                   c == L'}' || c == L'^') {
            wchar_t hex[8]{};
            swprintf_s(hex, L"%%%02X", static_cast<unsigned>(c) & 0xFF);
            uri += hex;
        } else {
            uri += c;
        }
    }
    if (uri.rfind(L"file:///", 0) != 0) {
        if (uri.size() >= 2 && uri[1] == L':') {
            uri = L"file:///" + uri;
        } else {
            uri = L"file://" + uri;
        }
    }
    return uri;
}

// Safe logging for an untrusted URI: no control characters, bounded length.
std::string clipUriForLog(std::string_view uri) {
    constexpr size_t kMaxLoggedChars = 160;
    const size_t n = uri.size() < kMaxLoggedChars ? uri.size() : kMaxLoggedChars;
    std::string out;
    out.reserve(n + 4);
    for (size_t i = 0; i < n; ++i) {
        const unsigned char c = static_cast<unsigned char>(uri[i]);
        out.push_back(c < 0x20 || c == 0x7f ? '?' : static_cast<char>(c));
    }
    if (uri.size() > kMaxLoggedChars) {
        out += "...";
    }
    return out;
}

std::string internalPageUriNarrow() { return utils::wideToUtf8(g_internalPageUri); }
std::string internalDirUriNarrow() { return utils::wideToUtf8(g_internalDirUri); }

// Reads a COM-allocated wide string, converts to UTF-8 and frees it.
std::string takeComString(LPWSTR value) {
    if (value == nullptr) {
        return {};
    }
    std::string out = utils::wideToUtf8(value);
    CoTaskMemFree(value);
    return out;
}

// MDN: review-smooth follow-up (P1) — keep the LAST issued handler alive
// until its completion fired (or failed synchronously). WebView2 holds its
// own reference while the creation is pending; this holder guarantees the
// object outlives the call even when creation fails immediately. Attach
// takes ownership without AddRef; Reset releases without deleting the
// object out from under WebView2 (AddRef/Release are real, see the
// handlers below).
ComPtr<IUnknown> g_environmentHandlerKeeper;
ComPtr<IUnknown> g_controllerHandlerKeeper;

// MDN: review-smooth follow-up (P1) — AddRef/Release are REAL: instances are
// heap-allocated per issued creation and kept alive by two references
// (WebView2's pending-creation reference + our keeper ComPtr). When the
// completion fires (or the creation failed synchronously), the last Release
// frees the object — no leak, no use-after-free, no process-lifetime
// singleton whose mutable generation a restart could overwrite.
class EnvironmentCompletedHandler final
    : public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
public:
    // MDN: review-smooth follow-up (P1) — ONE handler INSTANCE per issued
    // creation instead of a process-lifetime singleton: a restart that
    // re-issues environment creation while a previous completion is still
    // in flight no longer overwrites the shared m_issuedGeneration (the
    // old completion could then pass as "current" and install a duplicate
    // controller). The instance holds its own generation, and its lifetime
    // is managed by the ref count WebView2 holds while the creation is
    // pending: the keeper below Detach()es once the completion fired (or
    // the creation failed synchronously and the callback will never fire).
    explicit EnvironmentCompletedHandler(unsigned issuedGeneration)
        : m_issuedGeneration(issuedGeneration) {}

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
    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++m_refCount;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const unsigned long remaining = --m_refCount;
        if (remaining == 0) {
            delete this;
        }
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE Invoke(HRESULT errorCode, ICoreWebView2Environment* env) override {
        // MDN: review-smooth follow-up (P1) — the completion fired: release
        // the keeper's reference (Attach did not AddRef; this Drop balances
        // it). The object survives until WebView2 releases ITS reference
        // after this callback returns, so the method body runs on a live
        // object.
        g_environmentHandlerKeeper.Reset();
        if (g_lifecycleGeneration != m_issuedGeneration) {
            // MDN: audit fix — the panel was destroyed while the environment
            // was being created; do not resurrect any global state.
            utils::Log::info("WebView2 environment completed for a stale generation - ignored");
            return S_OK;
        }
        // MDN: audit fix 2026-12-28 — reset the in-flight flag only AFTER the
        // generation check: a stale callback resetting it early let a second
        // init start a duplicate environment while the first was still being
        // created (two controllers on one HWND, the first leaked).
        g_environmentInitPending = false;
        if (FAILED(errorCode) || env == nullptr) {
            const std::string reason =
                "WebView2 environment creation failed (hr=" +
                std::to_string(static_cast<long>(errorCode)) + ")";
            utils::Log::error(reason);
            notifyWebviewFailed(reason, false);
            return S_OK;
        }
        g_environment = env;
        createControllerForPanel();
        return S_OK;
    }

private:
    unsigned m_issuedGeneration = 0;
    unsigned long m_refCount = 1; // the creator's reference (the keeper)
};

// MDN: controller completed → wire events, navigate.
class ControllerCompletedHandler final
    : public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
public:
    // MDN: review-smooth follow-up (P1) — same per-issue instance pattern as
    // EnvironmentCompletedHandler: each controller creation gets its own
    // handler with its own generation; no shared mutable state to overwrite.
    explicit ControllerCompletedHandler(unsigned issuedGeneration)
        : m_issuedGeneration(issuedGeneration) {}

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
    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++m_refCount;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const unsigned long remaining = --m_refCount;
        if (remaining == 0) {
            delete this;
        }
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE Invoke(HRESULT errorCode,
                                     ICoreWebView2Controller* controller) override {
        // MDN: review-smooth follow-up (P1) — see the environment handler.
        g_controllerHandlerKeeper.Reset();
        if (g_lifecycleGeneration != m_issuedGeneration) {
            // MDN: audit fix — stale controller (panel destroyed while the
            // controller was being created). Close the orphan so it releases
            // its browser process and touch nothing else.
            utils::Log::info("WebView2 controller completed for a stale generation - ignored");
            if (controller != nullptr) {
                controller->Close();
            }
            return S_OK;
        }
        if (FAILED(errorCode) || controller == nullptr) {
            const std::string reason =
                "WebView2 controller creation failed (hr=" +
                std::to_string(static_cast<long>(errorCode)) + ")";
            utils::Log::error(reason);
            notifyWebviewFailed(reason, false);
            return S_OK;
        }
        g_controller = controller;
        controller->get_CoreWebView2(&g_webview);
        if (g_webview == nullptr) {
            utils::Log::error("get_CoreWebView2 returned null");
            notifyWebviewFailed("get_CoreWebView2 returned null", false);
            return S_OK;
        }

        // MDN: audit fix (review-flash-2, items 3/5) — generation token for
        // the per-webview event handlers registered below (WebMessageReceived,
        // NavigationCompleted, ProcessFailed): a late event from a previous
        // webview incarnation must not fire the page-ready callback or tear
        // down the CURRENT attempt.
        const unsigned issued = g_lifecycleGeneration;

        // Register the WebMessageReceived handler.
        // MDN: the JS side posts STRINGS (JSON.stringify'd objects) via
        // chrome.webview.postMessage(json). For a string message
        // get_WebMessageAsJson returns the string JSON-ENCODED as a whole
        // (quotes escaped — observed live: "{\"type\":...}" with literal
        // backslashes), which broke the naive substring parsing downstream.
        // TryGetWebMessageAsString returns the string as-is; fall back to
        // the JSON form only when the message is not a string.
        // MDN: audit fix (review-flash-2, item 5) — capture the generation
        // at registration: a late message from a previous webview
        // incarnation must not feed the CURRENT panel/pipeline state.
        EventRegistrationToken token{};
        g_webview->add_WebMessageReceived(
            Microsoft::WRL::Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                [issued](ICoreWebView2*,
                         ICoreWebView2WebMessageReceivedEventArgs* args)
                    -> HRESULT {
                    if (issued != g_lifecycleGeneration) {
                        utils::Log::info("WebMessageReceived for a stale generation - ignored");
                        return S_OK;
                    }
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

        // MDN: backlog P1.10 — compute the internal URIs before wiring the
        // navigation lock: the host page (the only navigable document) and the
        // preview directory (the only loadable resources).
        g_internalDirUri = toFileUri(hostPageDirectory());
        g_internalPageUri = toFileUri(hostPageDirectory() + L"\\index.html");

        // MDN: backlog P1.10 — harden WebView2 settings. The preview never
        // needs DevTools, context menus (which offer "Open link in new window"
        // / "View source"), script dialogs or host objects. WebView2's own
        // status bar is redundant with the DOM status bar and can show hover
        // URLs; it stays enabled for now only to avoid changing the layout
        // contract — the navigation/resource locks are what enforce safety.
        Microsoft::WRL::ComPtr<ICoreWebView2Settings> settings;
        if (SUCCEEDED(g_webview->get_Settings(&settings)) && settings != nullptr) {
            settings->put_AreDevToolsEnabled(FALSE);
            settings->put_AreDefaultContextMenusEnabled(FALSE);
            settings->put_AreDefaultScriptDialogsEnabled(FALSE);
            settings->put_AreHostObjectsAllowed(FALSE);

            // MDN: backlog P1.11 — the preview has no search of its own: native
            // Notepad++ Find/Replace (Ctrl+F) is the only find mechanism
            // (AGENTS.md §3). Browser accelerator keys are off so WebView2
            // never opens its own find bar (Ctrl+F) or zoom/print shortcuts —
            // those keys fall through to Notepad++'s accelerator table.
            // ICoreWebView2Settings3 (runtime 1.0.774+) is optional: an older
            // runtime simply keeps the default and Ctrl+F still reaches
            // Notepad++ because the N++ accelerator table handles it first.
            Microsoft::WRL::ComPtr<ICoreWebView2Settings3> settings3;
            if (SUCCEEDED(settings.As(&settings3)) && settings3 != nullptr) {
                const HRESULT acceleratorHr =
                    settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
                if (FAILED(acceleratorHr)) {
                    utils::Log::warn(
                        "WebView2 settings: put_AreBrowserAcceleratorKeysEnabled "
                        "failed (hr=" +
                        std::to_string(static_cast<long>(acceleratorHr)) + ")");
                }
            } else {
                utils::Log::warn("WebView2 settings: ICoreWebView2Settings3 "
                                 "unavailable (runtime too old); browser "
                                 "accelerator keys stay at default");
            }
        }

        // MDN: backlog P1.10 — navigation lock. The preview may only show the
        // internal host page. Every other navigation (clicked link, redirect,
        // script-initiated, iframe, meta refresh, window.location) is
        // cancelled. An http/https external URL is opened in the system
        // browser ONLY when the navigation was user-initiated (a click or
        // Enter on a link) and passed the strict allowlist; programmatic /
        // automatic navigations never launch anything ("a markdown file could
        // open web pages by itself").
        EventRegistrationToken navigationToken{};
        g_webview->add_NavigationStarting(
            Microsoft::WRL::Callback<ICoreWebView2NavigationStartingEventHandler>(
                [](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                    LPWSTR rawUri = nullptr;
                    if (FAILED(args->get_Uri(&rawUri)) || rawUri == nullptr) {
                        args->put_Cancel(TRUE);
                        utils::Log::warn("navigation: blocked (no URI)");
                        return S_OK;
                    }
                    const std::string uri = takeComString(rawUri);
                    if (utils::isInternalPreviewUri(uri, internalPageUriNarrow())) {
                        // MDN: audit fix #2 (early ready) — record the host
                        // page's navigationId so NavigationCompleted can tell
                        // this boot apart from the initial about:blank.
                        UINT64 navId = 0;
                        if (SUCCEEDED(args->get_NavigationId(&navId))) {
                            g_hostPageNavId = navId;
                        }
                        return S_OK; // the internal host page: the only allowed document
                    }
                    args->put_Cancel(TRUE);
                    BOOL userInitiated = FALSE;
                    args->get_IsUserInitiated(&userInitiated);
                    if (userInitiated && utils::isSafeExternalUrl(uri)) {
                        openExternalUrl(uri, "navigation");
                    } else {
                        utils::Log::warn("navigation: blocked non-internal URI: " +
                                         clipUriForLog(uri));
                    }
                    return S_OK;
                })
                .Get(),
            &navigationToken);

        // MDN: backlog P1.10 — subframes get the same lock: nothing inside the
        // preview may navigate to an external document (an injected/raw
        // <iframe src="https://..."> would otherwise load it silently).
        EventRegistrationToken frameNavigationToken{};
        g_webview->add_FrameNavigationStarting(
            Microsoft::WRL::Callback<ICoreWebView2NavigationStartingEventHandler>(
                [](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                    LPWSTR rawUri = nullptr;
                    if (FAILED(args->get_Uri(&rawUri)) || rawUri == nullptr) {
                        args->put_Cancel(TRUE);
                        return S_OK;
                    }
                    const std::string uri = takeComString(rawUri);
                    if (!utils::isInternalPreviewResource(uri, internalDirUriNarrow())) {
                        args->put_Cancel(TRUE);
                        utils::Log::warn("frame navigation: blocked non-preview URI: " +
                                         clipUriForLog(uri));
                    }
                    return S_OK;
                })
                .Get(),
            &frameNavigationToken);

        // MDN: backlog P1.10 — popups: always cancel the new window. An
        // http/https URL is handed to the system browser only on a
        // user-initiated click (target=_blank); scripted window.open() is
        // cancelled without launching anything.
        EventRegistrationToken navToken{};
        g_webview->add_NewWindowRequested(
            Microsoft::WRL::Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                    args->put_Handled(TRUE);
                    LPWSTR rawUri = nullptr;
                    if (FAILED(args->get_Uri(&rawUri)) || rawUri == nullptr) {
                        return S_OK;
                    }
                    const std::string uri = takeComString(rawUri);
                    BOOL userInitiated = FALSE;
                    args->get_IsUserInitiated(&userInitiated);
                    if (userInitiated && utils::isSafeExternalUrl(uri)) {
                        openExternalUrl(uri, "new-window");
                    } else {
                        utils::Log::warn("new-window: blocked URI: " + clipUriForLog(uri));
                    }
                    return S_OK;
                })
                .Get(),
            &navToken);

        // MDN: backlog P1.10 — auto-load lock. Every resource request is
        // filtered: only files inside the preview directory (host page, the
        // bundle, local images) load; http(s)/data:/file-outside/etc. get a
        // synthetic 403. This is what stops raw <img src="https://..."> or
        // CSS url(...) in the document from touching the network without a
        // click ("WebView2 without external network requests", §10).
        g_webview->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        EventRegistrationToken resourceToken{};
        g_webview->add_WebResourceRequested(
            Microsoft::WRL::Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                [](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
                    Microsoft::WRL::ComPtr<ICoreWebView2WebResourceRequest> request;
                    if (FAILED(args->get_Request(&request)) || request == nullptr) {
                        return S_OK;
                    }
                    LPWSTR rawUri = nullptr;
                    if (FAILED(request->get_Uri(&rawUri)) || rawUri == nullptr) {
                        return S_OK;
                    }
                    const std::string uri = takeComString(rawUri);
                    if (utils::isInternalPreviewResource(uri, internalDirUriNarrow())) {
                        return S_OK; // internal file: let WebView2 load it
                    }
                    utils::Log::warn("resource request: blocked non-preview URI: " +
                                     clipUriForLog(uri));
                    if (g_environment != nullptr) {
                        Microsoft::WRL::ComPtr<ICoreWebView2WebResourceResponse> response;
                        if (SUCCEEDED(g_environment->CreateWebResourceResponse(
                                nullptr, 403, L"Blocked",
                                L"Content-Type: text/plain", &response)) &&
                            response != nullptr) {
                            args->put_Response(response.Get());
                        }
                    }
                    return S_OK;
                })
                .Get(),
            &resourceToken);

        // MDN: backlog P1.10 — cap the browser's own external-scheme launches
        // (ms-*, shell:, mailto:, custom protocols) on runtimes that expose
        // ICoreWebView2_18 (SDK 1.0.2210+). NavigationStarting already cancels
        // them; this is defence in depth for non-navigation launches.
        Microsoft::WRL::ComPtr<ICoreWebView2_18> webview18;
        EventRegistrationToken externalSchemeToken{};
        if (SUCCEEDED(g_webview.As(&webview18)) && webview18 != nullptr) {
            webview18->add_LaunchingExternalUriScheme(
                Microsoft::WRL::Callback<ICoreWebView2LaunchingExternalUriSchemeEventHandler>(
                    [](ICoreWebView2*, ICoreWebView2LaunchingExternalUriSchemeEventArgs* args)
                        -> HRESULT {
                        args->put_Cancel(TRUE);
                        LPWSTR rawUri = nullptr;
                        if (SUCCEEDED(args->get_Uri(&rawUri)) && rawUri != nullptr) {
                            utils::Log::warn("external scheme launch: blocked URI: " +
                                             clipUriForLog(takeComString(rawUri)));
                        }
                        return S_OK;
                    })
                    .Get(),
                &externalSchemeToken);
        }

        // MDN: backlog P1.10 — deny every browser permission request
        // (microphone, camera, geolocation, notifications, clipboard read,
        // MIDI, ...): the preview is a read-only rendering surface and must
        // never prompt the user or expose host capabilities.
        EventRegistrationToken permissionToken{};
        g_webview->add_PermissionRequested(
            Microsoft::WRL::Callback<ICoreWebView2PermissionRequestedEventHandler>(
                [](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                    args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
                    return S_OK;
                })
                .Get(),
            &permissionToken);

        // MDN: track page readiness — messages posted before the page boots
        // are lost (no JS listener yet). The C++ side flushes its pending
        // content when onWebview2PageReady fires.
        // MDN: audit fix — only a SUCCESSFUL navigation marks the page ready.
        // A failed load (bundle missing, disk error) must NOT fire the ready
        // callback: the pending content would be flushed into a page with no
        // JS listener and silently lost.
        // MDN: audit fix #2 (early ready) — WebView2 starts on about:blank
        // and fires NavigationCompleted for it BEFORE our Navigate(uri)
        // loads the host page. Treating that first completion as "page
        // ready" flushed setContent into about:blank (no JS listener) and
        // the preview stayed permanently blank — the content was never
        // re-sent after the real host page booted (observed live: "page
        // ready: flushing pending content" 24 ms after controller creation,
        // then no sectionsChanged ever). Guard: NavigationStarting records
        // the navigationId of the internal host page; NavigationCompleted
        // only boots the pipeline for THAT navigation (NavigationCompleted
        // exposes no URI — the id is the join key).
        // MDN: audit fix (review-flash-2, item 5) — generation captured at
        // registration; a delayed completion after destroy/retry (or from a
        // previous webview) must not boot the pipeline of the current one.
        // MDN: audit fix (review-flash-2, item 2) — a FAILED host-page load
        // (missing/broken resources/preview/index.html) used to be log-only:
        // the panel kept g_webviewReady=true and stayed blank with no retry.
        // Only the RECORDED host-page navigation is escalated — a cancelled
        // navigation (blocked link, about:blank) also completes with
        // isSuccess=FALSE and must not tear down a working preview.
        EventRegistrationToken navCompletedToken{};
        g_webview->add_NavigationCompleted(
            Microsoft::WRL::Callback<ICoreWebView2NavigationCompletedEventHandler>(
                [issued](ICoreWebView2*,
                         ICoreWebView2NavigationCompletedEventArgs* args)
                    -> HRESULT {
                    if (issued != g_lifecycleGeneration) {
                        utils::Log::info("NavigationCompleted for a stale generation - ignored");
                        return S_OK;
                    }
                    BOOL isSuccess = FALSE;
                    if (SUCCEEDED(args->get_IsSuccess(&isSuccess)) && !isSuccess) {
                        UINT64 failedNavId = 0;
                        const bool hostNav =
                            SUCCEEDED(args->get_NavigationId(&failedNavId)) &&
                            failedNavId != 0 && failedNavId == g_hostPageNavId;
                        COREWEBVIEW2_WEB_ERROR_STATUS errorStatus =
                            COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                        args->get_WebErrorStatus(&errorStatus);
                        const std::string reason =
                            "WebView2 host page failed to load (webErrorStatus=" +
                            std::to_string(static_cast<int>(errorStatus)) + ")";
                        if (hostNav) {
                            utils::Log::error(reason);
                            notifyWebviewFailed(reason, false);
                        } else {
                            // about:blank or a cancelled navigation (blocked
                            // link): not the host page boot — log only.
                            utils::Log::info("navigation failed (non-host, ignored): " + reason);
                        }
                        return S_OK;
                    }
                    UINT64 navId = 0;
                    // MDN: audit fix #2 (continued) — require a RECORDED,
                    // MATCHING navigationId. The initial about:blank
                    // completes with an id that never passed NavigationStarting
                    // (observed 0; Navigate() is async so g_hostPageNavId is
                    // often still 0 at that moment — 0 == 0 would let the
                    // about:blank completion boot the pipeline early and
                    // lose the flush). Nonzero AND equal is the host page.
                    if (FAILED(args->get_NavigationId(&navId)) || navId == 0 ||
                        navId != g_hostPageNavId) {
                        // about:blank or a cancelled/stale navigation — not
                        // the host page boot; never mark the core ready.
                        return S_OK;
                    }
                    webview2PageReady(issued);
                    return S_OK;
                })
            .Get(),
            &navCompletedToken);

        // MDN: audit fix 2026-12-28 (P0) — ProcessFailed fires for browser/
        // renderer/GPU crashes (COREWEBVIEW2_PROCESS_FAILED_KIND_*). A fatal
        // failure must not leave a "ready" panel with a dead webview: it
        // reaches the panel through notifyWebviewFailed (→
        // kWebviewUnavailableMsg), which tears the dead webview down and
        // shows the fallback; the next toggle retries.
        // MDN: audit fix (review-flash-2, items 3/4/6) — policy:
        //  - FATAL (escalate both pre- and post-boot): BROWSER_PROCESS_EXITED
        //    (the whole browser is gone) and RENDER_PROCESS_EXITED (the main
        //    renderer died; the preview cannot recover on its own). Post-boot
        //    a browser exit is a "webview died" — same channel; the panel
        //    resets its ready flags and the next toggle retries.
        //  - NON-FATAL (log only, never escalate): GPU_PROCESS_EXITED,
        //    UTILITY_PROCESS_EXITED, SANDBOX_HELPER_PROCESS_EXITED, PPAPI_*,
        //    FRAME_RENDER_PROCESS_EXITED (a subframe renderer, not the main
        //    one), RENDER_PROCESS_UNRESPONSIVE (WebView2 recovers/reloads),
        //    UNKNOWN. ICoreWebView2ProcessFailedEventArgs exposes no frame
        //    info, so the kind is the only discriminator: RENDER_PROCESS_EXITED
        //    is the main-frame kind and FRAME_RENDER_PROCESS_EXITED the
        //    subframe kind — hence the latter stays log-only.
        //  - The generation is captured at REGISTRATION (not read at Invoke):
        //    a ProcessFailed delivered for an old webview must not notify
        //    about / tear down the current attempt.
        EventRegistrationToken processFailedToken{};
        g_webview->add_ProcessFailed(
            Microsoft::WRL::Callback<ICoreWebView2ProcessFailedEventHandler>(
                [issued](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
                    if (issued != g_lifecycleGeneration) {
                        utils::Log::info("ProcessFailed for a stale generation - ignored");
                        return S_OK;
                    }
                    COREWEBVIEW2_PROCESS_FAILED_KIND kind =
                        COREWEBVIEW2_PROCESS_FAILED_KIND_UNKNOWN_PROCESS_EXITED;
                    if (FAILED(args->get_ProcessFailedKind(&kind))) {
                        kind = COREWEBVIEW2_PROCESS_FAILED_KIND_UNKNOWN_PROCESS_EXITED;
                    }
                    const std::string reason =
                        "WebView2 process failed (kind=" +
                        std::to_string(static_cast<int>(kind)) + ")";
                    utils::Log::error(reason);
                    bool fatal = false;
                    // MDN: audit fix (review-flash-2, item 4) — the panel
                    // fallback names the fatal failure in plain words: a
                    // post-boot browser exit is a "webview died".
                    const char* fatalReason = "WebView2 process failed";
                    switch (kind) {
                    case COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED:
                        fatalReason = "WebView2 browser process exited";
                        fatal = true;
                        break;
                    case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED:
                        fatalReason = "WebView2 renderer process exited";
                        fatal = true;
                        break;
                    default:
                        break;
                    }
                    if (!fatal) {
                        // Non-fatal kinds: log only in BOTH pre- and post-boot
                        // (see the policy comment above).
                        return S_OK;
                    }
                    // The panel callback posts kWebviewUnavailableMsg with
                    // wParam = current generation (== issued, checked above)
                    // and lParam = postBoot; it ignores a PRE-boot alarm that
                    // lost the race against a successful page load.
                    notifyWebviewFailed(fatalReason, g_webviewReadyGlobal);
                    return S_OK;
                })
            .Get(),
            &processFailedToken);

        // MDN: §10 Reader mode — AcceleratorKeyPressed (on the CONTROLLER,
        // not the webview) is the only way to see keys pressed while the
        // webview has focus: the host page never gets them (it is not
        // focusable from the user's perspective) and Notepad++'s accelerator
        // table is bypassed once WebView2 captures input. Esc must leave
        // reader mode (AGENTS.md §10): handle the key and swallow it, so the
        // page's own Esc handlers (if any) do not also run.
        EventRegistrationToken acceleratorToken{};
        g_controller->add_AcceleratorKeyPressed(
            Microsoft::WRL::Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
                [issued](ICoreWebView2Controller*,
                         ICoreWebView2AcceleratorKeyPressedEventArgs* args) -> HRESULT {
                    if (issued != g_lifecycleGeneration) {
                        return S_OK; // stale incarnation - let it be
                    }
                    COREWEBVIEW2_KEY_EVENT_KIND kind{};
                    UINT vk = 0;
                    if (FAILED(args->get_KeyEventKind(&kind)) ||
                        FAILED(args->get_VirtualKey(&vk))) {
                        return S_OK;
                    }
                    if (kind == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN &&
                        vk == VK_ESCAPE) {
                        args->put_Handled(TRUE);
                        notifyEscapePressed();
                    }
                    return S_OK;
                })
                .Get(),
            &acceleratorToken);

        // Navigate to the host page. Theme arrives via WebMessage after boot
        // (no query string: file:// URLs with a query may fail to resolve).
        // MDN: Navigate expects a URI, not a filesystem path — a bare
        // "C:\...\index.html" was treated as a relative URL and failed to
        // load the bundle (the preview stayed blank in WebView2). The URI was
        // built by toFileUri() above and is reused verbatim here.
        g_webview->Navigate(g_internalPageUri.c_str());

        // MDN: the panel may already be sized — controller creation is async,
        // so apply the current client rect now (WM_SIZE only fires on changes).
        // The ButtonBar owns the left strip (§10): the webview starts to its
        // right; preview_panel re-fits it on WM_SIZE.
        const HWND panel = previewWindowHandle();
        if (panel != nullptr) {
            RECT rc{};
            if (GetClientRect(panel, &rc)) {
                const int bar = buttonBarWidth();
                // MDN: review-ergo P1 — bounds are relative to the parent
                // HWND: shifting only rc.right would leave the webview
                // OVERLAPPING the bar (it must start AT bar, i.e. also move
                // rc.left). layoutPanelChildren re-fits the full geometry
                // (bar + toc + status) right after this initial fit.
                rc.left = bar;
                g_controller->put_Bounds(rc);
            }
        }
        utils::Log::info("WebView2 controller created; navigating to host page");
        return S_OK;
    }

private:
    // MDN: audit fix (review-flash-2, item 3) — generation captured when the
    // controller creation was issued (set by createControllerForPanel).
    unsigned m_issuedGeneration = 0;
    unsigned long m_refCount = 1; // the creator's reference (the keeper)
};

// MDN: the panel layer stores its handle + host page dir here before init.
HWND g_panelHandle = nullptr;
std::wstring g_hostPageDir;
bool g_panelDark = false;
std::function<void()> g_pageReadyCallback;

} // namespace

// MDN: called from the NavigationCompleted handler — the JS core is booted.
// MDN: audit fix (review-flash-2, item 5) — the completed navigation carries
// the generation it was registered with: a late completion from a previous
// webview incarnation must not boot the pipeline of the current one.
void webview2PageReady(unsigned issued) {
    if (issued != g_lifecycleGeneration) {
        utils::Log::info("page ready for a stale generation - ignored");
        return;
    }
    // MDN: audit fix 2026-12-28 — record boot state for ProcessFailed
    // triage (init failure vs runtime crash of a working preview).
    g_webviewReadyGlobal = true;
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

void setWebview2FailedCallback(
    std::function<void(const std::string& reason, bool postBoot)> onFailed) {
    g_webviewFailedCallback = std::move(onFailed);
}

unsigned webview2LifecycleGeneration() {
    return g_lifecycleGeneration;
}

void createControllerForPanel() {
    HWND parent = previewWindowHandle();
    if (parent == nullptr || g_environment == nullptr) {
        // MDN: audit fix (review-flash-2, item 1) — this early return was
        // log-only: the panel stayed "ready" forever with no webview.
        const std::string reason =
            "WebView2 controller creation skipped (no panel/environment)";
        utils::Log::error(reason);
        notifyWebviewFailed(reason, false);
        return;
    }
    // MDN: review-smooth follow-up (P1) — per-issue handler instance with
    // its own generation. A restart issued while the previous creation is
    // still in flight cannot overwrite this handler's generation anymore.
    const unsigned issued = g_lifecycleGeneration;
    auto* handler = new ControllerCompletedHandler(issued);
    g_controllerHandlerKeeper.Attach(handler); // keeper owns our reference
    const HRESULT hr = g_environment->CreateCoreWebView2Controller(
        parent, handler);
    if (FAILED(hr)) {
        // MDN: audit fix (review-flash-2, item 1) — SYNCHRONOUS failure: the
        // completion handler will never fire, so notify from here; the panel
        // drops out of the "ready" state and can retry on the next toggle
        // instead of staying blank until an N++ restart.
        const std::string reason =
            "WebView2 controller creation failed (hr=" +
            std::to_string(static_cast<long>(hr)) + ")";
        utils::Log::error(reason);
        notifyWebviewFailed(reason, false);
        // MDN: review-smooth follow-up (P1) — synchronous failure: the
        // completion will never fire, so WebView2 will never Release its
        // reference. Drop the keeper's reference so the handler object is
        // freed by its real ref counting (AddRef/Release are genuine for
        // the lifetime accounting below).
        g_controllerHandlerKeeper.Reset();
    }
}

bool initWebview2(HWND /*parent*/, bool darkTheme,
                  std::function<void(const std::string&)> onMessage) {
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
    // MDN: browser arguments are set at ENVIRONMENT creation only (see
    // browserArgumentsForSmoothScrolling above for the mapping). A change
    // applies on the NEXT webview restart: a live environment cannot be
    // re-created in place. The options object is held in a ComPtr: creation
    // is asynchronous and WebView2 reads the AdditionalBrowserArguments
    // string after this function returns.
    g_environmentOptions = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    if (g_environmentOptions == nullptr) {
        // MDN: review-smooth item 2 (Ergo) — WRL::Make returns nullptr on
        // OOM; dereferencing it would crash the whole Notepad++ process.
        // Bail out through the standard init-failure path instead.
        g_environmentInitPending = false;
        utils::Log::error("CoreWebView2EnvironmentOptions allocation failed");
        return false;
    }
    // MDN: review-smooth follow-up (item 4) — HRESULT check: a failed
    // put_AdditionalBrowserArguments silently left the OS default in
    // charge; log it so the mismatch (menu says ON, browser follows the OS
    // setting) is diagnosable instead of mysterious.
    const HRESULT argsHr = g_environmentOptions->put_AdditionalBrowserArguments(
        browserArgumentsForSmoothScrolling(
            settings::current().smoothScrollingEnabled));
    if (FAILED(argsHr)) {
        utils::Log::warn("WebView2: put_AdditionalBrowserArguments failed (hr=" +
                         std::to_string(static_cast<long>(argsHr)) +
                         "); smooth-scrolling follows the OS default");
    }
    // MDN: review-smooth follow-up (P1) — per-issue handler instance (see
    // createControllerForPanel): each environment creation gets its own
    // handler with its own generation; a restart issued while the previous
    // creation is in flight cannot overwrite it.
    auto* envHandler = new EnvironmentCompletedHandler(g_lifecycleGeneration);
    g_environmentHandlerKeeper.Attach(envHandler); // keeper owns our reference
    const HRESULT hr = g_createEnvironment(nullptr, userDataFolder.c_str(),
                                            g_environmentOptions.Get(),
                                            envHandler);
    if (FAILED(hr)) {
        g_environmentInitPending = false;
        g_environmentOptions.Reset();
        utils::Log::error("CreateCoreWebView2EnvironmentWithOptions failed");
        // MDN: review-smooth follow-up (P1) — synchronous failure: the
        // completion will never fire; drop the keeper reference (see the
        // comment in createControllerForPanel).
        g_environmentHandlerKeeper.Reset();
        return false;
    }
    return true;
}

void resizeWebview2(int width, int height) {
    if (g_controller == nullptr) return;
    // MDN: review2-flash P1 — the docked panel only: the webview starts
    // right of the ButtonBar strip. In the reader window there is no bar —
    // the left offset must be 0 there (an unconditional bar shift would
    // left-crop 26px and right-pad 26px of dead space). The controller
    // cannot ask WebView2 for its current parent, so the render layer's
    // reader-mode predicate (the same one layoutPanelChildren uses) is the
    // source of truth for which host owns the visual right now.
    const int bar = readerWindowActive() ? 0 : buttonBarWidth();
    RECT bounds{bar, 0, bar + width, height};
    g_controller->put_Bounds(bounds);
}

bool reparentWebview2(HWND newParent) {
    if (g_controller == nullptr || newParent == nullptr) return false;
    // MDN: §10 Reader mode — the controller's visual lives on its parent
    // window; put_ParentWindow moves it (the webview keeps its state, the
    // JS core keeps running). Bounds are the caller's business
    // (resizeWebview2); NotifyParentWindowPositionChanged is needed only
    // while floating (WM_MOVE of the reader window).
    const HRESULT hr = g_controller->put_ParentWindow(newParent);
    if (FAILED(hr)) {
        utils::Log::error("put_ParentWindow failed (hr=" +
                          std::to_string(static_cast<long>(hr)) + ")");
        return false;
    }
    return true;
}

void notifyWebview2ParentMoved() {
    if (g_controller == nullptr) return;
    g_controller->NotifyParentWindowPositionChanged();
}

void setWebview2EscapeCallback(std::function<void()> onEscape) {
    g_escapeCallback = std::move(onEscape);
}

void postJsonToPreview(const std::string& json) {
    if (g_webview == nullptr) return;
    const std::wstring wide = utils::utf8ToWide(json);
    // MDN: transport is PostWebMessageAsJson per the protocol spec (§12):
    // event.data arrives as a parsed object. Investigated 2026-12-28: an
    // earlier switch to PostWebMessageAsString was a false workaround — the
    // "silent preview" was actually two unrelated bugs (the about:blank
    // navigation race, fixed by the navigationId guard above, and the
    // tasklist.js `env is not defined` render crash, fixed in preview/src/
    // core/tasklist.js). An A/B probe on the live runtime confirmed AsJson
    // delivers the exact setContent payload (S_OK + sectionsChanged), and
    // the app log shows 235 successful AsJson renders on Dec 19-23
    // including 58 KB documents. The JS receiver still accepts BOTH
    // shapes (decodeHostMessage in preview/src/api.js).
    // MDN: HRESULT check — AsJson parses the string as JSON and returns
    // E_INVALIDARG for invalid JSON, delivering nothing. The old call
    // ignored the HRESULT, so a broken payload would have vanished
    // silently. Logging the failure makes that case diagnosable.
    const HRESULT hr = g_webview->PostWebMessageAsJson(wide.c_str());
    if (FAILED(hr)) {
        char hex[16]{};
        snprintf(hex, sizeof(hex), "0x%08lX", static_cast<unsigned long>(hr));
        utils::Log::error(std::string("PostWebMessageAsJson failed hr=") + hex +
                          " jsonLen=" + std::to_string(json.size()));
    }
}

bool isWebview2Ready() {
    return g_webview != nullptr;
}

bool showPrintUI() {
    if (g_webview == nullptr) return false;
    // MDN: ICoreWebView2_16::ShowPrintUI (SDK 1.0.4370.26; runtime 1.0.1518+).
    // SYSTEM = native Windows print dialog, the one Notepad++ users know;
    // BROWSER = Edge's own print preview dialog (not used here).
    Microsoft::WRL::ComPtr<ICoreWebView2_16> webview16;
    if (FAILED(g_webview.As(&webview16)) || webview16 == nullptr) {
        utils::Log::warn("print: ICoreWebView2_16 unavailable (runtime too old)");
        return false;
    }
    const HRESULT hr = webview16->ShowPrintUI(COREWEBVIEW2_PRINT_DIALOG_KIND_SYSTEM);
    if (FAILED(hr)) {
        utils::Log::error("print: ShowPrintUI failed (hr=" +
                          std::to_string(static_cast<long>(hr)) + ")");
        return false;
    }
    utils::Log::info("print: system print dialog requested");
    return true;
}

void setWebview2PageReadyCallback(std::function<void()> onReady) {
    g_pageReadyCallback = std::move(onReady);
}

void destroyWebview2() {
    // MDN: audit fix — invalidate every in-flight async completion FIRST:
    // a stale environment/controller handler arriving after this point must
    // not write into the (about-to-be-cleared) globals.
    ++g_lifecycleGeneration;
    // MDN: audit fix (review-flash-2, item 3) — clear the boot flag BEFORE
    // closing the controller: a ProcessFailed raised while the webview is
    // being closed must not be mistaken for a post-boot death of the next
    // incarnation.
    g_webviewReadyGlobal = false;
    if (g_controller != nullptr) {
        g_controller->Close();
        g_controller.Reset();
    }
    g_webview.Reset();
    g_environment.Reset();
    g_environmentOptions.Reset();
    // MDN: review-smooth follow-up (P1) — release the keeper references for
    // any creation still in flight: its generation check now fails anyway
    // (the generation was just bumped), so letting the completion fire on a
    // dying object buys nothing. A synchronous failure already Reset them.
    g_environmentHandlerKeeper.Reset();
    g_controllerHandlerKeeper.Reset();
    g_environmentInitPending = false;
    g_panelHandle = nullptr;
    g_messageHandler = nullptr;
    g_escapeCallback = nullptr;
    // MDN: audit fix (review-flash-2, minor) — symmetry with g_messageHandler:
    // no callback from the destroyed incarnation may outlive it.
    g_webviewFailedCallback = nullptr;
    g_pageReadyCallback = nullptr;
    g_internalPageUri.clear();
    g_internalDirUri.clear();
    g_hostPageNavId = 0;
}

} // namespace mn::render

#else // !MDN_HAS_WEBVIEW2

// MDN: builds without the vendored SDK headers still link: the preview panel
// shows its fallback surface and both export and print report "not ready".
#include "render/webview2_controller.h"

#include <functional>
#include <string>

namespace mn::render {

bool initWebview2(HWND, bool, std::function<void(const std::string&)>) { return false; }
void resizeWebview2(int, int) {}
bool reparentWebview2(HWND) { return false; }
void notifyWebview2ParentMoved() {}
void setWebview2EscapeCallback(std::function<void()>) {}
void postJsonToPreview(const std::string&) {}
bool isWebview2Ready() { return false; }
bool showPrintUI() { return false; }
void setWebview2FailedCallback(std::function<void(const std::string&, bool)>) {}
unsigned webview2LifecycleGeneration() { return 0; }
void setWebview2PageReadyCallback(std::function<void()>) {}
void destroyWebview2() {}
void setPanelHandleForController(HWND, std::wstring, bool) {}

} // namespace mn::render

#endif // MDN_HAS_WEBVIEW2
