#include "render/preview_panel.h"

#include <windows.h>

#include <string>

#include "Docking.h"
#include "Notepad_plus_msgs.h"
#include "npp/npp_plugin_api.h"
#include "utils/log.h"
#include "utils/str.h"
#include "webview2_loader.h"

namespace mn::render {
namespace {

constexpr wchar_t kPanelClassName[] = L"MarkdownNativePreviewPanel";
constexpr wchar_t kPanelTitle[] = L"MarkdownNative Preview";

HWND g_panel = nullptr;
bool g_visible = false;
bool g_dark = false;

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
    DrawTextW(hdc, L"MarkdownNative preview\r\nM0 placeholder - WebView2 core arrives in M1",
              -1, &mutableTextRect, DT_LEFT | DT_TOP | DT_NOPREFIX);
}

LRESULT CALLBACK panelWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        const HDC hdc = BeginPaint(hwnd, &ps);
        paintFallback(hdc, ps.rcPaint);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1; // painting covers everything
    case WM_SIZE:
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    case WM_DESTROY:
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

    // M0: verify the WebView2 loader situation but render our own fallback.
    const auto loader = loadWebView2Loader();
    utils::Log::info(std::string("M0 panel created; WebView2 loader: ") +
                     (loader == LoaderResult::Ok ? "ok" : "missing (fallback shown)"));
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
}

bool isPanelVisible() { return g_visible; }

HWND panelHandle() { return g_panel; }

void applyDarkMode(bool dark) {
    g_dark = dark;
    if (g_panel != nullptr) {
        InvalidateRect(g_panel, nullptr, TRUE);
    }
}

void destroyPanel() {
    if (g_panel != nullptr) {
        DestroyWindow(g_panel);
        g_panel = nullptr;
    }
    g_visible = false;
}

} // namespace mn::render
