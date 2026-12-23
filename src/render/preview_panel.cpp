#include "render/preview_panel.h"

#include <windows.h>

#include <string>

#include "Docking.h"
#include "dockingResource.h" // DMN_CLOSE (vendored N++ header)
#include "Notepad_plus_msgs.h"
#include "npp/npp_plugin_api.h"
#include "settings/settings_store.h"
#include "render/content_pipeline.h"
#include "render/scroll_sync.h"
#include "utils/log.h"
#include "utils/str.h"
#include "webview2_controller.h"
#include "webview2_loader.h"

#include <vector>

namespace mn::render {
namespace {

constexpr wchar_t kPanelClassName[] = L"MarkdownNativePreviewPanel";
constexpr wchar_t kPanelTitle[] = L"MarkdownNative Preview";

HWND g_panel = nullptr;
bool g_visible = false;
bool g_dark = false;
bool g_webviewReady = false;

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
    DrawTextW(hdc,
              L"MarkdownNative preview\r\n"
              L"WebView2 unavailable - check runtime installation",
              -1, &mutableTextRect, DT_LEFT | DT_TOP | DT_NOPREFIX);
}

// MDN: JSON messages from the preview core. M2: scroll sync
// (previewScrolled → editor), sectionsChanged → geometry refresh; taskToggle
// and linkClick arrive with the edit/command layer (M3/M4).
void onPreviewMessage(const std::string& json) {
    utils::Log::info("preview message: " + json.substr(0, 200));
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
    // MDN: scroll-sync — sectionsChanged carries the preview section geometry
    // (id + height pairs) the editor→preview mapping needs.
    const size_t sectionsPos = json.find("\"sections\"");
    if (sectionsPos != std::string::npos) {
        std::vector<int> ids;
        std::vector<int> heights;
        size_t pos = json.find("{\"id\"", sectionsPos);
        while (pos != std::string::npos) {
            const size_t idPos = json.find("\"id\":", pos);
            const size_t hPos = json.find("\"height\":", pos);
            const size_t next = json.find("{\"id\"", pos + 1);
            const bool heightBeforeNext =
                hPos != std::string::npos &&
                (next == std::string::npos || hPos < next);
            if (idPos == std::string::npos) {
                break;
            }
            // MDN: an empty section has no "height" key (only "id"), so a
            // missing height must not break parsing of the remaining records
            // (height 0 is correct for an empty section).
            auto parseNum = [&](size_t keyEnd) -> int {
                const char* p = json.c_str() + keyEnd;
                if (*p == '"') {
                    ++p;
                }
                return atoi(p);
            };
            if (hPos != std::string::npos && heightBeforeNext) {
                heights.push_back(parseNum(hPos + 9));
            } else {
                heights.push_back(0);
            }
            ids.push_back(parseNum(idPos + 5));
            pos = next;
        }
        // MDN: always hand the layout over, including an EMPTY section list:
        // an emptied document used to keep the previous geometry, so scroll
        // sync mapped stale sections.
        scrollSyncOnSectionsChanged(ids.data(), heights.data(), ids.size());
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
    if (loadWebView2Loader() != LoaderResult::Ok) {
        utils::Log::warn("WebView2 loader unavailable - fallback surface shown");
        return;
    }
    // MDN: host page = <pluginDir>\preview\index.html (deployed by dev_install).
    setPanelHandleForController(g_panel, pluginDllDirectory() + L"\\preview", g_dark);
    // MDN: content held before the page boots flushes through this callback
    // (NavigationCompleted → contentPipelineOnPageReady).
    setWebview2PageReadyCallback(contentPipelineOnPageReady);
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
    case WM_ERASEBKGND:
        return 1; // painting covers everything
    case WM_SIZE:
        if (g_webviewReady) {
            resizeWebview2(LOWORD(lParam), HIWORD(lParam));
        }
        return 0;
    case WM_DESTROY:
        destroyWebview2();
        g_webviewReady = false;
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

} // namespace mn::render
