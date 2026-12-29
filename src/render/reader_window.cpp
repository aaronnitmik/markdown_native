// MarkdownNative — §10 Reader mode implementation: a floating frameless
// window that hosts the preview above the editor. AGENTS.md §10: "Reader
// mode: плавающее безрамочное окно превью; Esc — вернуть в док". Notepad++
// cannot hide its editor pane, so reader mode floats the preview over it.
//
// Window: WS_POPUP (frameless) with a slim caption-like drag strip at the
// top (a real caption would reintroduce the frame we must not have). The
// webview is re-parented into this window (webview2_controller::
// reparentWebview2) and sized to its client area. Esc (captured by the
// controller's AcceleratorKeyPressed handler), the strip's close glyph and
// the NPPN_SHUTDOWN path all funnel into exitReaderMode().
#include "render/reader_window.h"

#include <windows.h>
#include <windowsx.h>

#include <string>

#include "Notepad_plus_msgs.h"
#include "Scintilla.h"
#include "npp/npp_plugin_api.h"
#include "render/preview_panel.h"
#include "render/webview2_loader.h"
#include "render/webview2_controller.h"
#include "settings/settings_store.h"
#include "utils/dpi.h"
#include "utils/log.h"

namespace mn::render {

namespace {

constexpr wchar_t kReaderClassName[] = L"MarkdownNativeReaderWindow";
// MDN: the drag strip at the top of the frameless window — a stand-in for a
// caption (drag + close glyph + the Esc hint). 28px like StackEdit's bar.
constexpr int kReaderStripHeight = 28;

HWND g_readerWindow = nullptr;
bool g_readerClassRegistered = false;
// MDN: focus-mode mirror for the caret policy (see applyFocusMode); the
// setting itself lives in settings_store, this tracks the policy we last
// pushed to Scintilla (it resets when the editor recreates styles).
bool g_focusModeActive = false;

void layoutReaderClient() {
    if (g_readerWindow == nullptr) return;
    RECT rc{};
    GetClientRect(g_readerWindow, &rc);
    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;
    // The webview fills everything under the drag strip.
    resizeWebview2(width, height - kReaderStripHeight);
}

LRESULT CALLBACK readerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            const HDC hdc = BeginPaint(hwnd, &ps);
            if (hdc != nullptr) {
                // Strip background: dark/light token like the panel.
                const bool dark = previewDarkMode();
                const HBRUSH brush =
                    CreateSolidBrush(dark ? RGB(0x25, 0x25, 0x25) : RGB(0xF3, 0xF3, 0xF3));
                RECT strip{0, 0, ps.rcPaint.right, kReaderStripHeight};
                FillRect(hdc, &strip, brush);
                DeleteObject(brush);
                // Title + Esc hint.
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, dark ? RGB(0xDD, 0xDD, 0xDD) : RGB(0x33, 0x33, 0x33));
                // MDN: review2-flash P2 — -1: the literal is 50 wchar, the
                // old hard-coded 48 cropped the tail ("...to doc").
                TextOutW(hdc, 10, 6,
                         L"MarkdownNative — Reader mode (Esc returns to dock)",
                         -1);
                EndPaint(hwnd, &ps);
            }
            return 0;
        }
        case WM_LBUTTONDOWN:
            // MDN: drag the frameless window from anywhere in the strip.
            if (GET_Y_LPARAM(lParam) < kReaderStripHeight) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            }
            return 0;
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            // MDN: review2-flash P2 — DPI-scale the minimum track size
            // (320x240 was raw pixels: at 200% the window shrank to a
            // 160x120 logical sliver).
            mmi->ptMinTrackSize.x = utils::scaleForDpi(320, hwnd);
            mmi->ptMinTrackSize.y = utils::scaleForDpi(240, hwnd);
            return 0;
        }
        case WM_SIZE:
            layoutReaderClient();
            return 0;
        case WM_MOVE:
            // MDN: WebView2 needs this so its own popups (context menu)
            // follow the floating window.
            notifyWebview2ParentMoved();
            return 0;
        case WM_CLOSE:
            // MDN: review2-flash P1 — Alt+F4 / SC_CLOSE on the frameless
            // window: route through the SAME exit path as Esc (re-parent
            // the webview, sync the setting/menu), never DefWindowProc's
            // bare destroy (which would orphan the webview on a dead parent
            // and leave readerModeEnabled=true in the INI).
            exitReaderMode();
            return 0;
        case WM_DESTROY:
            g_readerWindow = nullptr;
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void ensureReaderClass() {
    if (g_readerClassRegistered) return;
    WNDCLASSW wc{};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = readerWndProc;
    wc.hInstance = pluginModuleHandle();
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr; // WM_ERASEBKGND + WM_PAINT draw the tokens
    wc.lpszClassName = kReaderClassName;
    g_readerClassRegistered = RegisterClassW(&wc) != 0;
}

} // namespace

bool readerWindowActive() { return g_readerWindow != nullptr; }

// MDN: review2-flash P1 — see header. Invoked at the END of exitReaderMode
// (after the state is cleared), on the UI thread.
void (*g_readerExitCallback)() = nullptr;

void setReaderExitCallback(void (*callback)()) { g_readerExitCallback = callback; }

bool enterReaderMode() {
    if (g_readerWindow != nullptr) return true; // already floating
    const HWND panel = panelHandle();
    if (panel == nullptr) {
        utils::Log::warn("reader mode: panel not created");
        return false;
    }
    if (!isWebview2Ready()) {
        utils::Log::warn("reader mode: WebView2 not ready");
        return false;
    }
    ensureReaderClass();
    // MDN: place the window over the panel's current screen rectangle (the
    // user's eye is there) at a comfortable reading size (80% of the work
    // area, like StackEdit's reader centered on the content).
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int width = (work.right - work.left) * 4 / 5;
    const int height = (work.bottom - work.top) * 4 / 5;
    const int x = work.left + ((work.right - work.left) - width) / 2;
    const int y = work.top + ((work.bottom - work.top) - height) / 2;
    g_readerWindow = CreateWindowExW(
        WS_EX_TOPMOST, kReaderClassName, L"MarkdownNative Reader",
        WS_POPUP | WS_SIZEBOX, x, y, width, height,
        npp::g_nppData._nppHandle, nullptr, pluginModuleHandle(), nullptr);
    if (g_readerWindow == nullptr) {
        utils::Log::error("reader mode: CreateWindowExW failed");
        return false;
    }
    if (!reparentWebview2(g_readerWindow)) {
        DestroyWindow(g_readerWindow);
        g_readerWindow = nullptr;
        return false;
    }
    layoutReaderClient();
    ShowWindow(g_readerWindow, SW_SHOW);
    UpdateWindow(g_readerWindow);
    utils::Log::info("reader mode: preview re-parented to the floating window");
    return true;
}

void exitReaderMode() {
    if (g_readerWindow == nullptr) return;
    const HWND panel = panelHandle();
    // MDN: review2-flash P1 — clear the state FIRST: previewPanelRelayout →
    // layoutPanelChildren gates resizeWebview2 on !readerWindowActive(), so
    // relayouting while g_readerWindow is still set silently skips the web
    // fit and the docked panel keeps the reader's stale bounds until the
    // next WM_SIZE.
    HWND reader = g_readerWindow;
    g_readerWindow = nullptr;
    if (panel != nullptr) {
        reparentWebview2(panel);
        // MDN: restore the docked layout immediately (the panel does not get
        // a WM_SIZE on re-parent — the bounds stayed those of the reader).
        // The full §10 geometry (bar/toc/status) is reapplied by the panel's
        // own layout function — the same path WM_SIZE uses.
        previewPanelRelayout();
    } else {
        // Panel gone (shutdown): release the visual so the window can die.
        destroyWebview2();
    }
    DestroyWindow(reader);
    // MDN: review-ergo P1 (state sync) — every exit path (Esc, the strip's
    // close glyph, NPPN_SHUTDOWN, the toggle command) funnels here, and the
    // persisted setting must follow: otherwise the menu check stays ON while
    // the floating window is gone (the bar's Reader button reads
    // readerWindowActive(), the menu reads the setting — they disagreed).
    if (settings::currentMutable().readerModeEnabled) {
        settings::currentMutable().readerModeEnabled = false;
        settings::save();
    }
    // MDN: review2-flash P1 — notify the main layer (menu checkmark +
    // ButtonBar repaint) from EVERY exit path: Esc inside the webview,
    // WM_CLOSE, restartPreviewWebview, shutdown. Runs after the state is
    // consistent again.
    if (g_readerExitCallback != nullptr) g_readerExitCallback();
    utils::Log::info("reader mode: preview returned to the dock");
}

bool focusModeActive() { return g_focusModeActive; }

void applyFocusMode(bool enabled) {
    g_focusModeActive = enabled;
    const HWND editor = npp::activeScintilla();
    if (editor == nullptr) return;
    // MDN: StackEdit's typewriter scrolling as Scintilla's Y caret policy:
    // STRICT = always center, SLOP = the slop zone, EVEN = even lines.
    // Slop = half the visible lines keeps the caret centered; disabling
    // restores N++'s own policy (CARET_SLOP|CARET_EVEN, the 0.15 ratio).
    if (enabled) {
        const LRESULT lines = npp::sciSend(SCI_LINESONSCREEN);
        const int slop = static_cast<int>(lines > 2 ? lines / 2 : 1);
        npp::sciSend(SCI_SETYCARETPOLICY, CARET_SLOP | CARET_EVEN | CARET_STRICT, slop);
    } else {
        npp::sciSend(SCI_SETYCARETPOLICY, CARET_SLOP | CARET_EVEN, 0);
    }
}

} // namespace mn::render
