#include "render/preview_panel.h"

#include <windows.h>

#include <string>

#include "Docking.h"
#include "dockingResource.h" // DMN_CLOSE (vendored N++ header)
#include "Notepad_plus_msgs.h"
#include "npp/npp_plugin_api.h"
#include "settings/settings_store.h"
#include "render/content_pipeline.h"
#include "render/export_html.h"
#include "render/external_launch.h"
#include "render/link_click.h"
#include "render/scroll_sync.h"
#include "render/task_toggle.h"
#include "render/task_toggle_command.h"
#include "utils/log.h"
#include "utils/str.h"
#include "webview2_controller.h"
#include "webview2_loader.h"

namespace mn::render {
namespace {

constexpr wchar_t kPanelClassName[] = L"MarkdownNativePreviewPanel";
constexpr wchar_t kPanelTitle[] = L"MarkdownNative Preview";
// MDN: backlog P1.4 — deferred Print runs from the panel's message pump, not
// inside the WebView2 WebMessageReceived callback.
constexpr UINT kRunPrintMsg = WM_APP + 0x51;
// MDN: audit fix 2026-12-28, renamed (review-flash-2, item 1) — the
// controller layer reports that the webview became unavailable (asynchronous
// init failure OR a fatal process exit, e.g. the browser process died) through
// the panel's message pump, not from inside the COM callback: the callback
// re-enters panel state while the WebView2 dispatch is still on the stack.
// wParam = lifecycle generation of the failed webview (a stale message from an
// already-destroyed incarnation is ignored); lParam = 1 when the host page had
// booted (post-boot death), 0 for a pre-boot failure.
constexpr UINT kWebviewUnavailableMsg = WM_APP + 0x52;

HWND g_panel = nullptr;
bool g_visible = false;
bool g_dark = false;
bool g_webviewReady = false;
// MDN: backlog P1.4 — page booted (NavigationCompleted fired) and the pending
// setContent was flushed. Export/print requests arriving earlier are deferred
// until the core has content, otherwise they would export an empty document.
bool g_pageReady = false;
std::wstring g_pendingExportPath; // save-dialog path of the in-flight export
bool g_printPending = false;      // Print clicked before the page was ready
// MDN: audit fix 2026-12-28 (P0), extended (review-flash-2, items 1/3) —
// reason of the last webview unavailability, shown on the fallback surface.
// Empty when the webview never failed. g_unavailableGeneration remembers which
// lifecycle the reason belongs to: a stale message must not overwrite the
// diagnostic of the current attempt.
std::string g_initFailReason;
std::string g_unavailableReason;
unsigned g_unavailableGeneration = 0;

// MDN: asks the preview core to build the export document. The file is written
// when the matching exportHtml message arrives (onPreviewMessage).
[[maybe_unused]] void sendExportRequest() {
    const std::string request = buildRequestExportJson();
    if (g_pendingExportPath.empty()) {
        utils::Log::warn("export: request without a target path");
        return;
    }
    utils::Log::info("export: requested -> " +
                     utils::wideToUtf8(g_pendingExportPath));
    postJsonToPreview(request);
}

void paintFallback(HDC hdc, const RECT& rc) {
    // Simple themed fallback surface (also used when WebView2 is unavailable).
    const HBRUSH brush = CreateSolidBrush(g_dark ? RGB(0x25, 0x25, 0x25) : RGB(0xF3, 0xF3, 0xF3));
    FillRect(hdc, &rc, brush);
    DeleteObject(brush);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, g_dark ? RGB(0xDD, 0xDD, 0xDD) : RGB(0x33, 0x33, 0x33));
    const RECT textRect{rc.left + 16, rc.top + 12, rc.right - 16, rc.bottom - 12};
    // MDN: DrawTextW needs a mutable LPRECT; our copy is local, const removed.
    RECT mutableTextRect = textRect;
    // MDN: audit fix 2026-12-28 (P0) — when the ASYNCHRONOUS init failed
    // (g_webviewReady was true, then a completion callback errored), show
    // the captured reason instead of the generic loader hint.
    // MDN: audit fix (review-flash-2, minor) — DT_WORDBREAK | DT_EDITCONTROL:
    // a long Reason (HRESULT text, web error) wraps inside the panel width
    // instead of being clipped at its right edge.
    if (!g_initFailReason.empty()) {
        const std::wstring wideReason = utils::utf8ToWide(g_initFailReason);
        std::wstring text = L"MarkdownNative preview\r\n";
        text += wideReason;
        text += L"\r\nThe preview will retry on the next panel toggle.";
        DrawTextW(hdc, text.c_str(), -1, &mutableTextRect,
                  DT_LEFT | DT_TOP | DT_NOPREFIX | DT_WORDBREAK | DT_EDITCONTROL);
    } else {
        DrawTextW(hdc,
                  L"MarkdownNative preview\r\n"
                  L"WebView2 unavailable - check runtime installation",
                  -1, &mutableTextRect,
                  DT_LEFT | DT_TOP | DT_NOPREFIX | DT_WORDBREAK | DT_EDITCONTROL);
    }
}

// MDN: JSON messages from the preview core. M2: scroll sync
// (previewScrolled → editor), sectionsChanged → geometry refresh; taskToggle
// arrives with the edit/command layer (M3/M4); linkClick is handled here
// (backlog P1.10 — the ONLY place an external URL can leave the process).
void onPreviewMessage(const std::string& json) {
    // MDN: a render failure inside the JS core must reach the log at ERROR
    // level — a silent exception there makes the preview look dead with no
    // diagnostic trail (found the tasklist env bug exactly this way).
    if (json.find("\"type\":\"renderError\"") != std::string::npos) {
        size_t pos = json.find("\"message\":\"");
        if (pos != std::string::npos) {
            const size_t start = pos + 12;
            const size_t end = json.find('"', start);
            if (end != std::string::npos) {
                utils::Log::error("preview render error: " +
                                  json.substr(start, end - start));
                return;
            }
        }
        utils::Log::error("preview render error (malformed report)");
        return;
    }
    utils::Log::info("preview message: " + json.substr(0, 200));
    // MDN: backlog P1.10 — a link click in the preview. The JS side posts
    // {"type":"linkClick","v":1,"url":"..."} and prevents the default
    // navigation; the C++ side re-validates the URL with the strict
    // http/https allowlist before handing it to ShellExecuteW. Anything else
    // (javascript:, file:, shell:, ms-*, data:, malformed frame) is ignored
    // and logged — never launched.
    if (json.find("\"type\":\"linkClick\"") != std::string::npos) {
        std::string url;
        if (!parseLinkClickMessage(json, url)) {
            utils::Log::warn("linkClick: malformed message ignored");
            return;
        }
        openExternalUrl(url, "linkClick");
        return;
    }
    // MDN: M4 taskToggle — a checkbox click in the preview flips the
    // "[ ]"/"[x]" marker in the SOURCE. The JS side computed the byte offset
    // from the same text it rendered; the C++ side re-validates the marker
    // byte before editing (a stale offset must never corrupt the document)
    // and applies the one-byte replacement inside one undo action. The
    // SCN_MODIFIED that follows pushes the updated text back to the preview.
    if (json.find("\"type\":\"taskToggle\"") != std::string::npos) {
        std::uint64_t offset = 0;
        bool checked = false;
        if (!parseTaskToggleMessage(json, offset, checked)) {
            utils::Log::warn("taskToggle: malformed message ignored");
            return;
        }
        applyTaskToggle(offset, checked);
        return;
    }
    // MDN: backlog P1.4 — the preview core answered requestExport with the
    // assembled standalone document. Decode the full payload (the HTML is a
    // JSON-escaped string) and write it to the path chosen in the save dialog.
    if (json.find("\"type\":\"exportHtml\"") != std::string::npos) {
        std::string html;
        if (!parseExportHtmlMessage(json, html)) {
            utils::Log::error("export: malformed exportHtml message");
            g_pendingExportPath.clear();
            return;
        }
        if (g_pendingExportPath.empty()) {
            utils::Log::warn("export: exportHtml arrived with no pending export");
            return;
        }
        const std::wstring path = g_pendingExportPath;
        g_pendingExportPath.clear();
        if (writeExportFile(path, html)) {
            utils::Log::info("export: wrote " + std::to_string(html.size()) +
                             " bytes to " + utils::wideToUtf8(path));
        } else {
            utils::Log::error("export: failed to write " + utils::wideToUtf8(path));
        }
        return;
    }
    // MDN: WYSIWYG budget (DoD §15.3) — pull renderMs/rttMs out of the
    // sectionsChanged stats without a full JSON parser: the fields ride
    // at the tail of the message (previewStats object).
    const size_t statsPos = json.find("\"previewStats\"");
    if (statsPos != std::string::npos) {
        const size_t renderPos = json.find("\"renderMs\":", statsPos);
        const size_t rttPos = json.find("\"rttMs\":", statsPos);
        if (renderPos != std::string::npos && rttPos != std::string::npos) {
            const int renderMs = atoi(json.c_str() + renderPos + 11);
            const int rttMs = atoi(json.c_str() + rttPos + 8);
            utils::Log::info("WYSIWYG budget: renderMs=" + std::to_string(renderMs) +
                             " rttMs=" + std::to_string(rttMs));
        }
    }
    // MDN: scroll-sync — sectionsChanged carries the preview section list. The
    // mapping is index-based (preview section i ↔ editor section i), so only
    // the COUNT is needed here; section heights are read live from the DOM by
    // the JS side (they change on resize/image load without a new message).
    const size_t sectionsPos = json.find("\"sections\"");
    if (sectionsPos != std::string::npos) {
        size_t count = 0;
        size_t pos = json.find("{\"id\"", sectionsPos);
        while (pos != std::string::npos) {
            ++count;
            pos = json.find("{\"id\"", pos + 1);
        }
        // MDN: always hand the count over, including ZERO: an emptied document
        // or a buffer switch must reset the layout, not keep the previous one.
        scrollSyncOnSectionsChanged(count);
        // MDN: backlog P1.4 — a deferred Print waits for the first render of the
        // freshly pushed document (sectionsChanged marks it done) so paper gets
        // the current buffer text, not an empty preview or a stale render.
        if (g_printPending) {
            g_printPending = false;
            if (g_panel != nullptr) {
                PostMessageW(g_panel, kRunPrintMsg, 0, 0);
            } else {
                showPrintUI();
            }
        }
    }
    // MDN: scroll-sync — preview scrolled: {sectionIdx, posInSection}.
    const size_t previewScrolledPos = json.find("\"previewScrolled\"");
    if (json.find("\"type\":\"previewScrolled\"") != std::string::npos) {
        const size_t idxPos = json.find("\"sectionIdx\":", previewScrolledPos == std::string::npos ? 0 : previewScrolledPos);
        const size_t posPos = json.find("\"posInSection\":", idxPos);
        if (idxPos != std::string::npos && posPos != std::string::npos) {
            scrollSyncOnPreviewScrolled(atoi(json.c_str() + idxPos + 13),
                                        atof(json.c_str() + posPos + 15));
        }
    }
}

void tryInitWebview2() {
#ifdef MDN_HAS_WEBVIEW2
    if (g_webviewReady) return;
    // MDN: audit fix 2026-12-28 — a fresh init attempt clears the stale
    // failure reason so the fallback surface does not show an old error
    // after a successful retry.
    g_initFailReason.clear();
    if (loadWebView2Loader() != LoaderResult::Ok) {
        utils::Log::warn("WebView2 loader unavailable - fallback surface shown");
        return;
    }
    // MDN: host page = <pluginDir>\preview\index.html (deployed by dev_install).
    setPanelHandleForController(g_panel, pluginDllDirectory() + L"\\preview", g_dark);
    // MDN: audit fix 2026-12-28 (P0), extended (review-flash-2, items 1-3) —
    // webview unavailability (async init failure, failed host-page load or a
    // fatal process exit) must reach the panel: without this, g_webviewReady
    // stayed true after the synchronous return of initWebview2 while no
    // webview ever existed, the fallback surface stopped painting and no
    // retry happened — an empty panel until N++ restart (AGENTS.md §10). The
    // callback marshals to the panel's own pump via kWebviewUnavailableMsg
    // with the lifecycle generation in wParam and postBoot in lParam.
    setWebview2FailedCallback([](const std::string& reason, bool postBoot) {
        // Capture the reason for the fallback surface BEFORE marshaling:
        // PostMessage carries no payload.
        g_unavailableReason = reason;
        g_unavailableGeneration = webview2LifecycleGeneration();
        if (g_panel == nullptr) {
            utils::Log::error("WebView2 unavailable (no panel): " + reason);
            return;
        }
        PostMessageW(g_panel, kWebviewUnavailableMsg,
                     static_cast<WPARAM>(g_unavailableGeneration), postBoot ? 1 : 0);
    });
    // MDN: content held before the page boots flushes through this callback
    // (NavigationCompleted → contentPipelineOnPageReady).
    setWebview2PageReadyCallback([] {
        contentPipelineOnPageReady();
        previewPanelOnPageReady();
    });
    g_webviewReady = initWebview2(g_panel, g_dark, onPreviewMessage);
    if (g_webviewReady) {
        RECT rc{};
        GetClientRect(g_panel, &rc);
        resizeWebview2(rc.right - rc.left, rc.bottom - rc.top);
    }
#endif
}

LRESULT CALLBACK panelWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NOTIFY: {
        // MDN: the docking container's caption close button routes through
        // DMM_CLOSE to SendNotify(hClient, DMN_CLOSE). Persist the hidden
        // state so the lazy registration on the next start keeps the panel
        // closed (bug: panel resurrected on every N++ start).
        const NMHDR* nmh = reinterpret_cast<const NMHDR*>(lParam);
        if (nmh != nullptr && nmh->code == DMN_CLOSE) {
            g_visible = false;
            settings::currentMutable().previewPanelVisible = false;
            settings::save();
            utils::Log::info("panel closed via container caption; saved hidden");
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        const HDC hdc = BeginPaint(hwnd, &ps);
        if (!g_webviewReady) {
            paintFallback(hdc, ps.rcPaint);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case kWebviewUnavailableMsg: {
        // MDN: audit fix (review-flash-2, items 1-5) — the webview is gone
        // (init failed, host page failed to load, or a fatal process exited).
        // wParam = lifecycle generation the failure belongs to: a late
        // message from a webview that was already destroyed (panel retry,
        // shutdown) must not tear down the CURRENT webview.
        const unsigned generation = static_cast<unsigned>(wParam);
        const bool postBoot = lParam != 0;
        if (generation != webview2LifecycleGeneration() ||
            generation != g_unavailableGeneration) {
            utils::Log::info("WebView2 unavailable message from a stale generation - ignored");
            return 0;
        }
        // A PRE-boot alarm can lose the race against a successful page load:
        // if the page booted meanwhile, the preview works — keep it.
        if (!postBoot && g_pageReady) {
            utils::Log::info("WebView2 unavailable alarm superseded by a booted page - ignored");
            return 0;
        }
        // Tear the dead webview down (a stale WebView2 HWND could cover the
        // fallback surface); destroyWebview2() bumps the lifecycle generation,
        // so duplicate notifications for the same failure are ignored above.
        destroyWebview2();
        g_webviewReady = false;
        g_pageReady = false;
        // MDN: audit fix (review-flash-2, item 5) — the content pipeline
        // caches the same page-ready state (and arranges the re-push of the
        // current document on the next boot); reset it together with the
        // panel flags, or the retried page would never receive content.
        contentPipelineOnWebviewFailed();
        g_initFailReason = g_unavailableReason;
        utils::Log::error("WebView2 unavailable - panel falling back");
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1; // painting covers everything
    case WM_SIZE:
        if (g_webviewReady) {
            resizeWebview2(LOWORD(lParam), HIWORD(lParam));
        }
        return 0;
    case kRunPrintMsg:
        // MDN: deferred Print — ShowPrintUI opens the system dialog; do it from
        // the panel's pump so the WebMessageReceived callback returns first.
        if (!showPrintUI()) {
            utils::Log::warn("print: deferred ShowPrintUI failed");
        }
        return 0;
    case WM_DESTROY:
        destroyWebview2();
        g_webviewReady = false;
        g_pageReady = false;
        g_initFailReason.clear();
        g_pendingExportPath.clear();
        g_printPending = false;
        g_panel = nullptr;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void registerPanelClass() {
    static bool registered = false;
    if (registered) {
        return;
    }
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = panelWndProc;
    wc.hInstance = pluginModuleHandle();
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kPanelClassName;
    RegisterClassExW(&wc);
    registered = true;
}

} // namespace

bool createPanel() {
    if (g_panel != nullptr) {
        return true;
    }
    registerPanelClass();
    g_panel = CreateWindowExW(0, kPanelClassName, kPanelTitle, WS_CHILD,
                               0, 0, 300, 200, // size managed by the docking manager
                               npp::g_nppData._nppHandle, nullptr, pluginModuleHandle(),
                               nullptr);
    if (g_panel == nullptr) {
        utils::Log::error("panel window creation failed");
        return false;
    }

    // Register with the N++ docking manager.
    DockedWidgetData data{};
    data.hClient = g_panel;
    data.pszName = kPanelTitle;
    data.dlgID = 0; // index of the toggle command in our FuncItem array (set in plugin.cpp)
    data.uMask = DWS_DF_CONT_RIGHT | DWS_USEOWNDARKMODE;
    data.pszModuleName = L"MarkdownNative.dll";
    npp::nppSend(NPPM_DMMREGASDCKDLG, 0, reinterpret_cast<LPARAM>(&data));

    // M1: create the WebView2 environment and load the preview bundle.
    tryInitWebview2();
    utils::Log::info(std::string("panel created; WebView2: ") +
                     (g_webviewReady ? "ready" : "fallback surface"));
    return true;
}

void showPanel(bool show) {
    if (g_panel == nullptr && show) {
        createPanel();
    }
    if (g_panel == nullptr) {
        return;
    }
    // MDN: audit fix 2026-12-28 (review follow-up) — retry a failed WebView2
    // init on the next panel SHOW. tryInitWebview2 bails out when
    // g_webviewReady is set, so the failed attempt's leftovers (a webview
    // that exists but never booted after a pre-boot ProcessFailed, or the
    // fallback surface after an env/controller failure) would otherwise
    // survive until an N++ restart — the fallback text promised a retry
    // that never happened. destroyWebview2() releases the half-dead objects
    // and bumps the lifecycle generation so stale completions are ignored.
    if (show && !g_webviewReady) {
        destroyWebview2();
        tryInitWebview2();
        InvalidateRect(g_panel, nullptr, TRUE);
    }
    npp::nppSend(show ? NPPM_DMMSHOW : NPPM_DMMHIDE, 0, reinterpret_cast<LPARAM>(g_panel));
    g_visible = show;
    // MDN: persist the visibility choice in our own INI: on the next start
    // NPPN_READY registers the docked tab only when it was visible, keeping
    // hidden containers hidden (N++ shows a container on first tab
    // registration even when config.xml says isVisible="no").
    settings::currentMutable().previewPanelVisible = show;
    settings::save();
}

bool isPanelVisible() { return g_visible; }

bool panelRestoredByHost() {
    // MDN: no NPPM_DMMGETPOS in the vendored headers (NPPMSG+36 exists in
    // newer N++ only) — detect the host-restored state directly: the panel
    // window is visible on screen while our own toggle flag says hidden.
    // N++ restores PluginDlg isVisible="yes" from config.xml after
    // NPPN_DMMREGASDCKDLG, before NPPN_READY (menu check and
    // toggle state were out of sync on startup).
    if (g_panel == nullptr || g_visible) {
        return false;
    }
    return IsWindowVisible(g_panel) == TRUE;
}

void adoptRestoredPanel() {
    g_visible = true;
    // The WebView2 controller was created for a hidden window in the worst
    // case; re-fit it to the current client size.
    if (g_webviewReady) {
        RECT rc{};
        GetClientRect(g_panel, &rc);
        resizeWebview2(rc.right - rc.left, rc.bottom - rc.top);
    }
    utils::Log::info("panel adopted: host-restored visibility accepted");
}

HWND panelHandle() { return g_panel; }

void applyDarkMode(bool dark) {
    g_dark = dark;
    // MDN: WebView2 preview handles themes via setTheme message.
    if (g_webviewReady) {
        postJsonToPreview(std::string("{\"type\":\"setTheme\",\"v\":1,\"theme\":\"") +
                          (dark ? "dark" : "light") + "\"}");
    }
    if (g_panel != nullptr && !g_webviewReady) {
        InvalidateRect(g_panel, nullptr, TRUE);
    }
}

void destroyPanel() {
    if (g_panel != nullptr) {
        DestroyWindow(g_panel); // WM_DESTROY calls destroyWebview2
        g_panel = nullptr;
    }
    g_visible = false;
}

// MDN: backlog P1.4 — standalone HTML export. The render lives in WebView2,
// so the panel must be created first (createPanel is called by the command
// when the panel was never registered). The request is held until the host
// page boots, then answered with exportHtml.
bool requestHtmlExport(const std::wstring& savePath) {
    if (savePath.empty()) {
        return false;
    }
#ifdef MDN_HAS_WEBVIEW2
    if (!g_webviewReady) {
        utils::Log::warn("export: preview is not ready");
        return false;
    }
    g_pendingExportPath = savePath;
    if (g_pageReady && isWebview2Ready()) {
        sendExportRequest();
    } else {
        utils::Log::info("export: deferred until the preview page is ready");
    }
    return true;
#else
    (void)g_webviewReady;
    utils::Log::warn("export: WebView2 unavailable");
    return false;
#endif
}

// MDN: backlog P1.4 — system print dialog for the current render
// (ICoreWebView2_16::ShowPrintUI / SYSTEM). The command pushes the current
// buffer text right before calling this, so the dialog opens from the next
// sectionsChanged — that guarantees the newest render, not a stale page.
bool printPreview() {
#ifdef MDN_HAS_WEBVIEW2
    if (!g_webviewReady) {
        utils::Log::warn("print: preview is not ready");
        return false;
    }
    g_printPending = true;
    utils::Log::info("print: waiting for the current render");
    return true;
#else
    (void)g_webviewReady;
    utils::Log::warn("print: WebView2 unavailable");
    return false;
#endif
}

// MDN: called right after contentPipelineOnPageReady (host page booted and the
// pending setContent flushed): release an export request that arrived earlier.
void previewPanelOnPageReady() {
    g_pageReady = true;
    // MDN: audit fix (review-flash-2, item 6) — the page booted, so the
    // webview IS available: restore the "ready" flag even if a PRE-boot
    // ProcessFailed alarm (e.g. a renderer restart during navigation) had
    // reached the panel first. Symmetry with the handler above: the panel
    // must not stay in fallback while the page is alive.
    g_webviewReady = true;
    // MDN: audit fix (theme) — dark mode may be enabled BEFORE the host page
    // boots; applyDarkMode skipped the setTheme message in that window, so
    // the preview stayed light while N++ was dark. The page booted with the
    // controller's initial theme flag (passed to initWebview2), but a theme
    // change delivered in between was lost — resend it now that the core is
    // listening.
    if (g_dark) {
        postJsonToPreview("{\"type\":\"setTheme\",\"v\":1,\"theme\":\"dark\"}");
    }
    if (!g_pendingExportPath.empty() && isWebview2Ready()) {
        sendExportRequest();
    }
}

} // namespace mn::render
