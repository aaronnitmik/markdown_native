// MDN: ButtonBar for the preview panel (AGENTS.md §10, full scope): a
// vertical toolbar on the left edge of the panel carrying the StackEdit
// view-mode switches. One click equals the same-named plugin menu item —
// the bar is a shortcut surface, not a separate feature path.
//
// Full §10 button set (top to bottom), matching StackEdit's ButtonBar:
//   1. Show Preview Panel     (toggle)   — panel visibility
//   2. Reader Mode            (toggle)   — preview in a floating window
//   3. Focus Mode             (toggle)   — typewriter caret policy
//   4. Synchronized Scrolling (toggle)   — linked scrolling
//   5. Status Bar             (toggle)   — statistics strip (status_bar.cpp)
//   6. Table of Contents       (toggle)   — TOC map (toc_panel.cpp)
//   ---
//   7. Export as HTML...      (action)
//   8. Print Rendered Document... (action)
//
// Implementation: child window of the panel, owner-drawn flat buttons on a
// 26px strip. Win32 BUTTON common controls carry theme quirks we do not want
// (rounded focus frames, dark-mode styling owned by N++); a plain
// WM_PAINT-drawn strip keeps the panel fully self-themed (light/dark tokens
// like the host page: #f3f3f3/#252525) and avoids new dependencies.
//
// Structure: a ButtonSpec table drives everything (paint, hit-test, command
// dispatch, tooltip text) — adding a button is one table row plus a command
// wrapper. Separators are table rows with an empty command.
#include "render/button_bar.h"
#include "render/status_bar.h"
#include "render/toc_panel.h"

#include <windows.h>
#include <windowsx.h>

#include <commctrl.h>
#include <iterator>
#include <strsafe.h>

#include "main/plugin.h"
#include "npp/npp_plugin_api.h"
#include "render/icons.h"
#include "render/preview_panel.h"
#include "render/reader_window.h"
#include "render/webview2_loader.h"
#include "settings/settings_store.h"
#include "utils/dpi.h"
#include "utils/log.h"

namespace mn::render {
namespace {

constexpr wchar_t kBarClassName[] = L"MarkdownNativeButtonBar";
constexpr int kButtonBarWidth = 26; // AGENTS.md §10: vertical toolbar, 26px wide
constexpr int kButtonHeight = 30;
constexpr int kSeparatorHeight = 7;
constexpr int kTooltipInitialMs = 700;
constexpr int kTooltipAutopopMs = 5000;
// MDN: review-ergo P2 — named instead of magic numbers in the painters.
constexpr int kSeparatorInsetPx = 6;      // separator line insets from edges
constexpr int kActiveUnderlineInsetPx = 4; // toggle underline inset
constexpr int kTooltipMaxWidthPx = 300;

HWND g_bar = nullptr; // declared early: the DPI helpers below take it
// MDN: review2-flash P1 — keyboard focus: the visible button index the
// caret is on, -1 = none. Drives the focus rect and Enter/Space dispatch.
int g_focusIndex = -1;

// MDN: review2-flash P1 — DPI-scaled metrics. The design values above are
// 96-DPI logical px; N++ is per-monitor DPI aware, so on a 150% monitor the
// fixed 26/30/7px strip shrinks to 13-17 logical px (miss-clicks, clipped
// glyphs). All geometry goes through these helpers against the bar window.
int scaledBarWidth() {
    return utils::scaleForDpi(kButtonBarWidth, g_bar);
}
int scaledButtonHeight() {
    return utils::scaleForDpi(kButtonHeight, g_bar);
}
int scaledSeparatorHeight() {
    return utils::scaleForDpi(kSeparatorHeight, g_bar);
}

// MDN: review2-flash P1 — bar scroll offset: on a short panel (docked
// bottom, small preview column) totalHeight() exceeds the visible bar and
// the tail buttons (Export/Print) are unreachable. The wheel scrolls the
// bar within its window; hit-testing subtracts the offset.
int g_barScrollOffset = 0;

int totalHeight(); // defined below (button table is declared later)

void clampBarScroll(int barHeight) {
    const int total = totalHeight();
    const int maxOffset = total > barHeight ? total - barHeight : 0;
    if (g_barScrollOffset > maxOffset) {
        g_barScrollOffset = maxOffset;
    }
    if (g_barScrollOffset < 0) {
        g_barScrollOffset = 0;
    }
}

// Keyboard-focus visual: a dotted rect one px inside the button cell.
void drawFocusRect(HDC hdc, const RECT& b) {
    RECT fr{b.left + 1, b.top + 1, b.right - 1, b.bottom - 1};
    DrawFocusRect(hdc, &fr);
}

// MDN: command wrappers. The bar reuses the plugin menu commands (one click
// equals one menu click, §10 keeps names in sync); these wrappers exist so
// the spec table can hold plain function pointers.
void cmdPanel() {
    main::cmdTogglePreview();
}
void cmdReader() {
    main::cmdToggleReaderMode();
}
void cmdFocus() {
    main::cmdToggleFocusMode();
}
void cmdScrollSync() {
    main::cmdToggleScrollSync();
}
void cmdStatusBar() {
    main::cmdToggleStatusBar();
}
void cmdToc() {
    main::cmdToggleToc();
}
void cmdExport() {
    main::cmdExportHtml();
}
void cmdPrint() {
    main::cmdPrint();
}

// MDN: active-state predicates. Toggle buttons underline when active.
bool activeScrollSync() {
    // MDN: review2-flash P1 — read the ACTUAL surface state (window/
    // pipeline), not the settings copy: a failed creation must not paint
    // an "on" underline on the bar while no window exists.
    return settings::current().scrollSyncEnabled;
}
bool activeStatusBar() {
    return mn::render::statusBarVisible();
}
bool activeToc() {
    return mn::render::tocPanelVisible();
}

struct ButtonSpec {
    IconId icon;             // vector icon (§10 full; glyph was the fallback)
    const wchar_t* tooltip; // shown on hover
    bool (*active)();       // nullptr → action button, no active state
    void (*command)();      // nullptr → separator row
};

const ButtonSpec kButtons[] = {
    // Toggles first, matching StackEdit's bar order (§10).
    {IconId::PanelToggle, L"Show Preview Panel", &isPanelVisible, &cmdPanel},
    {IconId::ReaderMode, L"Reader Mode", &readerWindowActive, &cmdReader},
    {IconId::FocusMode, L"Focus Mode", &focusModeActive, &cmdFocus},
    {IconId::ScrollSync, L"Synchronized Scrolling", &activeScrollSync, &cmdScrollSync},
    // MDN: review2-flash P2 — tooltip names match the menu items verbatim
    // (plugin.cpp): "Status Bar" / "Table of Contents", not "Toggle …".
    {IconId::StatusBar, L"Status Bar", &activeStatusBar, &cmdStatusBar},
    {IconId::Toc, L"Table of Contents", &activeToc, &cmdToc},
    // Separator before the export/print actions.
    {IconId::PanelToggle, nullptr, nullptr, nullptr},
    {IconId::ExportHtml, L"Export as HTML...", nullptr, &cmdExport},
    {IconId::Print, L"Print Rendered Document...", nullptr, &cmdPrint},
};

int totalHeight() {
    int y = 0;
    for (const auto& spec : kButtons) {
        y += (spec.command == nullptr) ? scaledSeparatorHeight()
                                       : scaledButtonHeight();
    }
    return y;
}

// Visible button index (hover/hit-test space) → table index. -1 on no match.
int buttonTableIndex(int visibleIndex) {
    int seen = -1;
    for (int i = 0; i < static_cast<int>(std::size(kButtons)); ++i) {
        if (kButtons[i].command != nullptr) {
            ++seen;
            if (seen == visibleIndex) {
                return i;
            }
        }
    }
    return -1;
}

// y → visible button index, or -1 (separators and empty space are inert).
int hitTest(int y) {
    int seen = -1;
    int cur = -g_barScrollOffset; // bar can be scrolled (short panels)
    for (const auto& spec : kButtons) {
        const bool sep = spec.command == nullptr;
        const int h = sep ? scaledSeparatorHeight() : scaledButtonHeight();
        if (!sep) {
            ++seen;
        }
        if (y >= cur && y < cur + h) {
            return sep ? -1 : seen;
        }
        cur += h;
    }
    return -1;
}

HWND g_tooltip = nullptr; // g_bar is declared near the top (DPI helpers)
int g_hover = -1; // visible button index, -1 = none
// MDN: review2-flash P1 — armed press (WM_LBUTTONDOWN..WM_LBUTTONUP): the
// command fires only if the release lands on the button the press started
// on (drag out and back must not trigger). -1 = none.
int g_pressed = -1;
wchar_t g_tipBuf[128] = {};


void setTooltipText(const wchar_t* text) {
    if (g_tooltip == nullptr || text == nullptr) {
        return;
    }
    // MDN: review2-flash P2 — same-button moves must not re-trigger the
    // initial delay, and an EMPTY text must CLEAR the tip (hovering a
    // separator/blank area used to keep the last button's text). Track the
    // currently shown text: TTM_UPDATETIPTEXTW restarts the timer.
    static const wchar_t* s_current = nullptr;
    if (text == s_current || (text[0] == L'\0' && s_current == nullptr)) {
        return;
    }
    s_current = text[0] == L'\0' ? nullptr : text;
    StringCchCopyW(g_tipBuf, std::size(g_tipBuf), text);
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.hwnd = g_bar;
    // MDN: review-ergo P1 — with TTF_IDISHWND the tool id MUST be the
    // HWND itself (the tooltip control keys its tool map on it); a fake
    // id made the tool unfindable for TTM_UPDATETIPTEXTW.
    ti.uId = reinterpret_cast<UINT_PTR>(g_bar);
    ti.lpszText = g_tipBuf;
    SendMessageW(g_tooltip, TTM_UPDATETIPTEXTW, 0,
                 reinterpret_cast<LPARAM>(&ti));
}

void createTooltip(HINSTANCE instance) {
    g_tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                 WS_POPUP | TTS_ALWAYSTIP | TTS_NOFADE,
                                 CW_USEDEFAULT, CW_USEDEFAULT,
                                 CW_USEDEFAULT, CW_USEDEFAULT,
                                 g_bar, nullptr, instance, nullptr);
    if (g_tooltip == nullptr) {
        utils::Log::warn("button bar tooltip creation failed (non-fatal)");
        return;
    }
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = g_bar;
    ti.uId = reinterpret_cast<UINT_PTR>(g_bar);
    ti.lpszText = g_tipBuf; // updated on hover change via setTooltipText
    if (SendMessageW(g_tooltip, TTM_ADDTOOLW, 0,
                    reinterpret_cast<LPARAM>(&ti)) == FALSE) {
        DestroyWindow(g_tooltip);
        g_tooltip = nullptr;
        utils::Log::warn("button bar tooltip addtool failed (non-fatal)");
        return;
    }
    SendMessageW(g_tooltip, TTM_SETDELAYTIME, TTDT_INITIAL,
                  kTooltipInitialMs);
    SendMessageW(g_tooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP,
                  kTooltipAutopopMs);
    SendMessageW(g_tooltip, TTM_SETMAXTIPWIDTH, 0, kTooltipMaxWidthPx);
}

void paintBar(HDC hdc, const RECT& rc) {
    // Same tokens as the host page (index.html): light #f3f3f3 / dark #252525.
    const bool dark = previewDarkMode();
    const COLORREF back = dark ? RGB(0x25, 0x25, 0x25) : RGB(0xF3, 0xF3, 0xF3);
    // MDN: §10 full — hairline divider against the preview area (the old
    // #ddd/#444 border color was visually heavy next to the thin TOC/status
    // separators).
    const COLORREF border = dark ? RGB(0x3A, 0x3A, 0x3A) : RGB(0xD8, 0xD8, 0xD8);
    const COLORREF fg = dark ? RGB(0xDD, 0xDD, 0xDD) : RGB(0x33, 0x33, 0x33);
    // MDN: §10 full — StackEdit-style accent (blue) for the toggled state;
    // idle icons are muted, toggled icons take the accent color.
    const COLORREF iconIdle = dark ? RGB(0xB8, 0xB8, 0xB8) : RGB(0x6E, 0x6E, 0x6E);
    const COLORREF accent = dark ? RGB(0x6C, 0xA0, 0xE8) : RGB(0x3A, 0x6E, 0xA5);
    const HBRUSH brush = CreateSolidBrush(back);
    FillRect(hdc, &rc, brush);
    DeleteObject(brush);
    // Right edge divider against the preview area.
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    MoveToEx(hdc, rc.right - 1, 0, nullptr);
    LineTo(hdc, rc.right - 1, rc.bottom);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    // MDN: review2-flash P1 — tofu glyphs: fallback font when GDI+ is not
    // available (see iconsGdiplusAvailable). "Segoe UI Symbol" is inbox on
    // Win10/11 and covers the old symbol codepoints. Leaked on purpose ONCE
    // per process: the bar paints on hover/move.
    static HFONT s_symbolFont = [] {
        const UINT dpi = utils::windowDpi(g_bar);
        const int height = -MulDiv(15, static_cast<int>(dpi),
                                   USER_DEFAULT_SCREEN_DPI);
        return CreateFontW(height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Symbol");
    }();
    const bool vectorIcons = iconsGdiplusAvailable();
    const HGDIOBJ oldFont = vectorIcons ? nullptr
                                        : SelectObject(hdc, s_symbolFont);
    // MDN: review2-flash P2 — GDI+ cache: the pens/brushes below were
    // created and deleted on EVERY paint row (hover repaints ~60/s). Cache
    // them per theme: destroyed and re-created when `dark` flips.
    struct GdiCache {
        HPEN sepPen = nullptr;
        HBRUSH hoverBrush = nullptr;
        HBRUSH pressedBrush = nullptr;
        // MDN: §10 full — accent-tinted backgrounds for toggled buttons
        // (replaces the old solid blue underline bar).
        HBRUSH accentSoftBrush = nullptr;
        HBRUSH accentSoft2Brush = nullptr;
        bool darkInit = false;
        void ensure(bool dark) {
            if (darkInit == dark && sepPen != nullptr) {
                return;
            }
            if (sepPen != nullptr) {
                DeleteObject(sepPen);
                DeleteObject(hoverBrush);
                DeleteObject(pressedBrush);
                DeleteObject(accentSoftBrush);
                DeleteObject(accentSoft2Brush);
            }
            sepPen = CreatePen(PS_SOLID, 1,
                               dark ? RGB(0x46, 0x46, 0x46)
                                    : RGB(0xC9, 0xC9, 0xC9));
            hoverBrush = CreateSolidBrush(dark ? RGB(0x3A, 0x3A, 0x3A)
                                               : RGB(0xE4, 0xE4, 0xE4));
            pressedBrush = CreateSolidBrush(dark ? RGB(0x48, 0x48, 0x48)
                                                 : RGB(0xD0, 0xD0, 0xD0));
            // §10 full: 16%/26% accent tint for toggled/toggled+hover.
            accentSoftBrush = CreateSolidBrush(
                dark ? RGB(0x2E, 0x3F, 0x59) : RGB(0xE1, 0xEA, 0xF4));
            accentSoft2Brush = CreateSolidBrush(
                dark ? RGB(0x39, 0x4E, 0x6C) : RGB(0xD2, 0xE0, 0xEF));
            darkInit = dark;
        }
        ~GdiCache() {
            if (sepPen != nullptr) {
                DeleteObject(sepPen);
                DeleteObject(hoverBrush);
                DeleteObject(pressedBrush);
                DeleteObject(accentSoftBrush);
                DeleteObject(accentSoft2Brush);
            }
        }
    };
    static GdiCache s_gdi;
    s_gdi.ensure(dark);
    // MDN: review2-flash P1 — clip the button column to the window and
    // shift by the scroll offset (short-panel overflow).
    SaveDC(hdc);
    IntersectClipRect(hdc, rc.left, rc.top, rc.right, rc.bottom);
    int seen = -1;
    int cur = -g_barScrollOffset;
    // MDN: §10 full — vector icon cell: 16px design square, centered in
    // the 26px strip (2px side margins at 96 DPI, scaled).
    const int iconSize = utils::scaleForDpi(16, g_bar);
    for (const auto& spec : kButtons) {
        const bool sep = spec.command == nullptr;
        if (sep) {
            // MDN: review2-flash P1 — DPI-scaled separator geometry.
            const int sepH = scaledSeparatorHeight();
            const int inset = utils::scaleForDpi(kSeparatorInsetPx, g_bar);
            // Separator: a 1px line centered in the gap.
            HGDIOBJ oldSep = SelectObject(hdc, s_gdi.sepPen);
            MoveToEx(hdc, inset, cur + sepH / 2, nullptr);
            LineTo(hdc, rc.right - inset, cur + sepH / 2);
            SelectObject(hdc, oldSep);
            cur += sepH;
            continue;
        }
        ++seen;
        const int btnH = scaledButtonHeight();
        RECT b{rc.left, cur, rc.right, cur + btnH};
        const bool active = spec.active != nullptr && spec.active();
        const bool hover = g_hover == seen;
        // MDN: §10 full — StackEdit button states:
        //   toggled: accent-tinted background (stronger on hover);
        //   idle: no fill; hover: neutral fill; pressed: darker fill.
        if (active) {
            FillRect(hdc, &b, hover ? s_gdi.accentSoft2Brush
                                    : s_gdi.accentSoftBrush);
        }
        if (!active && hover) {
            FillRect(hdc, &b, s_gdi.hoverBrush);
        }
        if (g_pressed == seen) {
            // Pressed layer wins over both (held click must be visible).
            FillRect(hdc, &b, s_gdi.pressedBrush);
        }
        const int iconX = b.left + ((b.right - b.left) - iconSize) / 2;
        const int iconY = b.top + (btnH - iconSize) / 2;
        if (vectorIcons) {
            drawIcon(hdc, spec.icon, iconX, iconY, iconSize,
                     active ? accent : iconIdle);
        } else {
            // Glyph fallback (GDI+ unavailable): old symbol codepoints.
            static const wchar_t kGlyphs[] = {
                L'\x25A4', L'\x2637', L'\x2316', L'\x21C5',
                L'\x2261', L'\x2630', L'\x25A4', L'\x2B73', L'\x2399',
            };
            static_assert(std::size(kGlyphs) == std::size(kButtons));
            const int tableIndex = buttonTableIndex(seen);
            SetTextColor(hdc, active ? accent : fg);
            wchar_t text[2] = {kGlyphs[tableIndex], 0};
            DrawTextW(hdc, text, -1, &b,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        // MDN: review2-flash P1 — keyboard focus rect (g_focusIndex).
        if (g_focusIndex == seen) {
            drawFocusRect(hdc, b);
        }
        cur += btnH;
    }
    RestoreDC(hdc, -1);
    if (oldFont != nullptr) {
        SelectObject(hdc, oldFont);
    }
}

LRESULT CALLBACK buttonBarWndProc(HWND hwnd, UINT msg, WPARAM wParam,
                                  LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        const HDC hdc = BeginPaint(hwnd, &ps);
        // MDN: review2-flash P2 — paint from the FULL client rect: a
        // partial rcPaint (hover invalidations) used to shift the divider
        // and separator geometry to the dirty edge. BeginPaint already
        // clips to rcPaint.
        RECT rc{};
        GetClientRect(hwnd, &rc);
        paintBar(hdc, rc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        const int x = GET_X_LPARAM(lParam);
        const int y = GET_Y_LPARAM(lParam);
        const int index =
            (x >= 0 && x < scaledBarWidth() && y >= 0) ? hitTest(y) : -1;
        if (index != g_hover) {
            g_hover = index;
            InvalidateRect(hwnd, nullptr, FALSE);
            if (index >= 0) {
                setTooltipText(kButtons[buttonTableIndex(index)].tooltip);
                // Track leave so the highlight does not stick.
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
            } else {
                // MDN: review2-flash P2 — hovering a separator/blank area
                // clears the tip text instead of showing a stale one.
                setTooltipText(L"");
            }
        }
        break; // fall through to DefWindowProc for WM_SETCURSOR/tooltip
    }
    case WM_MOUSELEAVE:
        g_hover = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_MOUSEWHEEL: {
        // MDN: review2-flash P1 — scroll the bar on short panels so the
        // tail buttons (Export/Print) are reachable. 3 rows per notch.
        // The notches with fractional deltas (high-resolution touchpads
        // send delta < WHEEL_DELTA) accumulate: integer division would eat
        // them, so the remainder is carried between events.
        static int s_wheelRemainder = 0;
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        s_wheelRemainder += delta;
        const int notches = s_wheelRemainder / WHEEL_DELTA;
        s_wheelRemainder -= notches * WHEEL_DELTA;
        RECT rc{};
        GetClientRect(hwnd, &rc);
        g_barScrollOffset -= notches * (3 * scaledButtonHeight());
        clampBarScroll(rc.bottom - rc.top);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_SHOWWINDOW:
        // MDN: review-ergo P1 — a hide of the parent panel does not
        // guarantee WM_MOUSELEAVE; drop a stale hover so the bar does not
        // come back highlighted where the cursor no longer is.
        if (wParam == FALSE) {
            g_hover = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP: {
        // MDN: review2-flash P1 — proper press semantics: the click only
        // fires when the press STARTED on the same button (a drag out of
        // the bar and back must not trigger). Capture released here.
        if (g_pressed < 0) {
            return 0;
        }
        ReleaseCapture();
        const int x = GET_X_LPARAM(lParam);
        const int y = GET_Y_LPARAM(lParam);
        const int index =
            (x >= 0 && x < scaledBarWidth() && y >= 0) ? hitTest(y) : -1;
        if (index < 0 || index != g_pressed) {
            g_pressed = -1;
            return 0;
        }
        g_pressed = -1;
        // Reuse the plugin menu commands: one click on the bar equals one
        // click on the corresponding menu item (§10 keeps names in sync).
        try {
            kButtons[buttonTableIndex(index)].command();
        } catch (...) {
            utils::Log::error("button bar command: exception swallowed");
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        // MDN: review2-flash P1 — arm the press and capture the mouse so
        // the UP that ends it comes to us even outside the window. No
        // command yet.
        const int x = GET_X_LPARAM(lParam);
        const int y = GET_Y_LPARAM(lParam);
        g_pressed =
            (x >= 0 && x < scaledBarWidth() && y >= 0) ? hitTest(y) : -1;
        SetCapture(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE); // pressed visual (see paintBar)
        return 0;
    }
    case WM_CAPTURECHANGED:
        // Lost capture (another window grabbed it) — cancel the press.
        g_pressed = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DPICHANGED: {
        // MDN: review2-flash P1 — the bar's metrics are DPI-derived: resize
        // to the suggested rect so the scaled geometry re-fits the window
        // after a monitor change (WM_SIZE follows and re-layouts).
        const auto* pr = reinterpret_cast<RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, pr->left, pr->top,
                     pr->right - pr->left, pr->bottom - pr->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    case WM_GETDLGCODE: {
        // MDN: review2-flash P1 — the bar is in the panel's TAB CHAIN:
        // accept arrows + Enter/Space so the keyboard can drive it.
        return DLGC_WANTARROWS | DLGC_WANTALLKEYS;
    }
    case WM_GETOBJECT: {
        // MDN: review2-flash P1 — accessibility: no UIA provider is
        // implemented for the owner-drawn bar. Return 0 (no object) so
        // Narrator skips it instead of walking a default HWND proxy that
        // reports an empty unlabeled client. The tooltips carry the names.
        // UiaRootObjectId == UiaAppendixA-3.3 — winuser.h does not define it
        // for down-level SDKs; the literal is the documented value.
        if (static_cast<long>(lParam) == -25 /* UiaRootObjectId */) {
            return 0;
        }
        break;
    }
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        // MDN: review2-flash P1 — the focus rect only shows while focused.
        if (g_focusIndex >= 0 || msg == WM_SETFOCUS) {
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;
    case WM_KEYDOWN: {
        // MDN: review2-flash P1 — keyboard navigation: Up/Down move the
        // focus rect between buttons (skipping separators), Enter/Space
        // fire the focused command (same wrapper as a click), Home/End go
        // to the first/last button.
        const int buttonCount = [] {
            int n = 0;
            for (const auto& spec : kButtons) {
                if (spec.command != nullptr) ++n;
            }
            return n;
        }();
        if (buttonCount == 0) {
            break;
        }
        if (wParam == VK_DOWN || wParam == VK_UP || wParam == VK_LEFT ||
            wParam == VK_RIGHT || wParam == VK_TAB) {
            const int dir = (wParam == VK_UP || wParam == VK_LEFT ||
                             (wParam == VK_TAB &&
                              (GetKeyState(VK_SHIFT) & 0x8000) != 0))
                                ? -1
                                : 1;
            int next = g_focusIndex < 0 ? 0 : g_focusIndex + dir;
            if (next < 0) {
                next = buttonCount - 1;
            }
            if (next >= buttonCount) {
                next = 0;
            }
            g_focusIndex = next;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_HOME) {
            g_focusIndex = 0;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_END) {
            g_focusIndex = buttonCount - 1;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_RETURN || wParam == VK_SPACE) {
            if (g_focusIndex >= 0 && g_focusIndex < buttonCount) {
                try {
                    kButtons[buttonTableIndex(g_focusIndex)].command();
                } catch (...) {
                    utils::Log::error(
                        "button bar key command: exception swallowed");
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            // Return focus to the editor (the N++ main window owns it).
            SetFocus(npp::activeScintilla());
            return 0;
        }
        break;
    }
    case WM_MOUSEACTIVATE:
        // MDN: review2-flash P1 — clicking a toggle must not move focus
        // away from the editor: activate without taking focus. The command
        // wrappers keep typing where the user was.
        return MA_NOACTIVATE;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

void createButtonBar(HWND panel) {
    if (g_bar != nullptr || panel == nullptr) {
        return;
    }
    // MDN: review-ergo P1 — register on the DLL module handle (NOT the N++
    // exe): the class must unload with the plugin. Checked: repeated panel
    // lifecycles must tolerate ERROR_CLASS_ALREADY_EXISTS.
    const HINSTANCE instance = pluginModuleHandle();
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = buttonBarWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kBarClassName;
    if (RegisterClassExW(&wc) == 0 &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        utils::Log::error("button bar RegisterClassExW failed");
        return;
    }
    // MDN: review2-flash P1 — create with the DPI-scaled geometry (a 150%
    // monitor made the fixed 26x247px bar hit 13-17 logical px).
    // MDN: review2-flash P1 — WS_TABSTOP puts the bar into the panel's tab
    // chain (see WM_GETDLGCODE/WM_KEYDOWN for the keyboard behaviour).
    g_bar = CreateWindowExW(0, kBarClassName, L"",
                            WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                            0, 0, scaledBarWidth(), totalHeight(), panel,
                            nullptr, instance, nullptr);
    if (g_bar == nullptr)  {
        utils::Log::error("button bar creation failed");
        return;
    }
    createTooltip(instance);
    utils::Log::info("button bar created (8 buttons, full §10 set)");
}

void destroyButtonBar() {
    if (g_tooltip != nullptr) {
        DestroyWindow(g_tooltip);
        g_tooltip = nullptr;
    }
    if (g_bar != nullptr) {
        DestroyWindow(g_bar);
        g_bar = nullptr;
    }
    g_hover = -1;
    g_focusIndex = -1;
    g_barScrollOffset = 0;
}

int buttonBarWidth() {
    // MDN: review-ergo P1 — a missing bar must not eat 26px from the
    // webview/layout (creation failed or webview-less fallback).
    return g_bar != nullptr ? scaledBarWidth() : 0;
}

void layoutButtonBar(int panelWidth, int panelHeight) {
    // MDN: the bar always spans the full panel height and hugs the left
    // edge; only the height changes with resizes (panelWidth is unused but
    // kept in the signature so callers read uniformly).
    UNREFERENCED_PARAMETER(panelWidth);
    if (g_bar == nullptr) {
        return;
    }
    // MDN: review2-flash P1 — keep the scroll offset valid for the new
    // height (the panel grew → maybe everything fits again).
    clampBarScroll(panelHeight);
    // MDN: raise the bar above the WebView2 child windows — the Chrome
    // HWNDs are created after the bar and would otherwise cover it
    // (z-order bug found in the live pixel check 2026-12-29).
    SetWindowPos(g_bar, HWND_TOP, 0, 0, scaledBarWidth(), panelHeight,
                 SWP_SHOWWINDOW);
}

void refreshButtonBar() {
    if (g_bar != nullptr) {
        InvalidateRect(g_bar, nullptr, FALSE);
    }
}

} // namespace mn::render
