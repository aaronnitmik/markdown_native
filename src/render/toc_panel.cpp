// MarkdownNative — §10 TOC panel implementation. WM_PAINT-drawn list (no
// common controls — theming owned here, like ButtonBar/StatusBar), entries
// parsed from sectionsChanged's "toc" tail. Click handling: the hit row's
// slug goes to the preview (scrollToAnchor, animated 360 ms per §5.7) and
// its sourceLine to the editor (SCI_GOTOLINE + caret visible).
#include "render/toc_panel.h"

#include <windows.h>
#include <windowsx.h>

#include <cstdio>
#include <string>
#include <vector>

#include "Notepad_plus_msgs.h"
#include "Scintilla.h"
#include "npp/npp_plugin_api.h"
#include "render/button_bar.h"
#include "render/preview_panel.h"
#include "render/status_bar.h"
#include "render/webview2_controller.h"
#include "render/webview2_loader.h"
#include "settings/settings_store.h"
#include "utils/log.h"
#include "utils/str.h"
#include "utils/dpi.h"

namespace mn::render {

namespace {

constexpr wchar_t kTocClassName[] = L"MarkdownNativeTocPanel";
constexpr int kTocWidth = 220;
constexpr int kTocRowHeight = 22;
constexpr int kTocIndentPx = 14;
// MDN: §10 full — header strip over the row list ("Table of Contents",
// muted small caps like StackEdit's Toc.vue header) and the active-row
// scroll-spy highlight (accent bar + tinted row).
constexpr int kTocHeaderHeight = 26;
HWND g_tocWindow = nullptr; // declared early: the DPI helpers below take it

// MDN: review2-flash P1 — DPI-scaled metrics (see utils/dpi.h): fixed px
// shrank to ~2/3 logical size on 150% monitors (unreadable 14px rows).
int scaledTocWidth() {
    return utils::scaleForDpi(kTocWidth, g_tocWindow);
}
int scaledRowHeight() {
    return utils::scaleForDpi(kTocRowHeight, g_tocWindow);
}
int scaledIndent() {
    return utils::scaleForDpi(kTocIndentPx, g_tocWindow);
}
int scaledHeaderHeight() {
    return utils::scaleForDpi(kTocHeaderHeight, g_tocWindow);
}

bool g_tocClassRegistered = false;
std::vector<TocEntry> g_entries;
int g_hoverRow = -1;
// MDN: §10 full — scroll-spy: the row of the heading the PREVIEW viewport
// is currently over (set from the JS side via setTocActiveSlug; -1 = none).
// The row list starts below the header, so the painter adds the header
// height to every row's y.
int g_activeRow = -1;

// MDN: review2-flash P1 — vertical scroll offset of the row list. The
// scrollbar was configured but nothing ever scrolled it (no WM_VSCROLL,
// no wheel, no keys; painter/hit-test ignored the offset), so rows below
// the visible fold were unreachable for long documents.
int g_scrollOffset = 0;

// Clamp the offset to the current list/client geometry; returns true when
// it changed (caller invalidates).
bool clampScrollOffset() {
    if (g_tocWindow == nullptr) return false;
    RECT rc{};
    if (!GetClientRect(g_tocWindow, &rc)) return false;
    const int visible = rc.bottom - rc.top;
    const int total = static_cast<int>(g_entries.size()) * scaledRowHeight();
    const int maxOffset = total > visible ? total - visible : 0;
    const int clamped = g_scrollOffset > maxOffset ? maxOffset : g_scrollOffset;
    if (clamped < 0) {
        g_scrollOffset = 0;
        return true;
    }
    if (clamped != g_scrollOffset) {
        g_scrollOffset = clamped;
        return true;
    }
    return false;
}

int rowFromY(int y) {
    if (y < scaledHeaderHeight()) return -1; // header strip is inert
    const int row = (y - scaledHeaderHeight() + g_scrollOffset) /
                    scaledRowHeight();
    return row >= 0 && row < static_cast<int>(g_entries.size()) ? row : -1;
}

void requestScrollToEntry(const TocEntry& entry) {
    // Editor leg: caret to the heading's source line.
    if (entry.sourceLine >= 0) {
        npp::sciSend(SCI_GOTOLINE, static_cast<WPARAM>(entry.sourceLine));
        npp::sciSend(SCI_SCROLLCARET);
    }
    // Preview leg: scrollToAnchor (animated, kAnchorScrollMs) — the JS core
    // owns the animation; we only forward the id (§5.7).
    if (!entry.slug.empty()) {
        // MDN: review2-flash P1 — v:1 required: decodeHostMessage rejects
        // any message whose `v` mismatches PROTOCOL_VERSION, so the old
        // missing-version payload was silently dropped by the preview.
        std::string json = "{\"type\":\"scrollToAnchor\",\"v\":1,\"id\":\"";
        // slug is produced by the pandoc slugger: [A-Za-z0-9_-] only — no
        // JSON escaping needed (verified by the golden tests' ids).
        json += entry.slug;
        json += "\"}";
        postJsonToPreview(json);
    }
}

LRESULT CALLBACK tocWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            const HDC hdc = BeginPaint(hwnd, &ps);
            if (hdc == nullptr) return 0;
            const bool dark = previewDarkMode();
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const HBRUSH back =
                CreateSolidBrush(dark ? RGB(0x25, 0x25, 0x25) : RGB(0xF3, 0xF3, 0xF3));
            FillRect(hdc, &rc, back);
            DeleteObject(back);
            const HPEN pen =
                CreatePen(PS_SOLID, 1, dark ? RGB(0x3A, 0x3A, 0x3A) : RGB(0xD9, 0xD9, 0xD9));
            const HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
            MoveToEx(hdc, rc.left, rc.top, nullptr);
            LineTo(hdc, rc.left, rc.bottom); // separator on the LEFT edge
            SelectObject(hdc, oldPen);
            DeleteObject(pen);
            SetBkMode(hdc, TRANSPARENT);
            // MDN: §10 full — panel font: Segoe UI 12px (matches the status
            // bar and the StackEdit TOC scale).
            const HFONT baseFont = [] {
                const UINT dpi = utils::windowDpi(g_tocWindow);
                const int height = -MulDiv(12, static_cast<int>(dpi),
                                          USER_DEFAULT_SCREEN_DPI);
                return CreateFontW(height, 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                                  FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                  CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            }();
            const HFONT boldFont = [] {
                const UINT dpi = utils::windowDpi(g_tocWindow);
                const int height = -MulDiv(12, static_cast<int>(dpi),
                                          USER_DEFAULT_SCREEN_DPI);
                return CreateFontW(height, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE,
                                  FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                  CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            }();
            const HGDIOBJ oldFont = SelectObject(hdc, baseFont);
            // MDN: §10 full — header strip ("Table of Contents", muted).
            {
                const int headerH = scaledHeaderHeight();
                const HPEN hairline = CreatePen(
                    PS_SOLID, 1,
                    dark ? RGB(0x3A, 0x3A, 0x3A) : RGB(0xD8, 0xD8, 0xD8));
                const HPEN oldHair = static_cast<HPEN>(SelectObject(hdc, hairline));
                MoveToEx(hdc, rc.left, rc.top + headerH - 1, nullptr);
                LineTo(hdc, rc.right, rc.top + headerH - 1);
                SelectObject(hdc, oldHair);
                DeleteObject(hairline);
                SetTextColor(hdc, dark ? RGB(0x9A, 0x9A, 0x9A)
                                       : RGB(0x8A, 0x8A, 0x8A));
                RECT headerRc{rc.left + utils::scaleForDpi(10, g_tocWindow),
                              rc.top, rc.right, rc.top + headerH};
                DrawTextW(hdc, L"Table of Contents", -1, &headerRc,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE |
                              DT_END_ELLIPSIS);
            }
            if (g_entries.empty()) {
                const wchar_t* empty = L"(no headings)";
                SetTextColor(hdc, dark ? RGB(0x88, 0x88, 0x88) : RGB(0x99, 0x99, 0x99));
                TextOutW(hdc, utils::scaleForDpi(8, g_tocWindow),
                         scaledHeaderHeight() +
                             utils::scaleForDpi(6, g_tocWindow),
                         empty, 13);
            } else {
                const int rowH = scaledRowHeight();
                const int accent = dark ? RGB(0x6C, 0xA0, 0xE8)
                                        : RGB(0x3A, 0x6E, 0xA5);
                for (size_t i = 0; i < g_entries.size(); ++i) {
                    const int y = scaledHeaderHeight() +
                                 static_cast<int>(i) * rowH - g_scrollOffset;
                    if (y + rowH < ps.rcPaint.top ||
                        y > ps.rcPaint.bottom + scaledHeaderHeight()) {
                        continue; // clipped row
                    }
                    RECT row{rc.left, y, rc.right, y + rowH};
                    // MDN: §10 full — active row (scroll-spy): accent-tinted
                    // fill + accent text; hover keeps its neutral fill.
                    const bool activeRow =
                        static_cast<int>(i) == g_activeRow;
                    if (activeRow) {
                        const HBRUSH activeBrush = CreateSolidBrush(
                            dark ? RGB(0x2E, 0x3F, 0x59)
                                 : RGB(0xE1, 0xEA, 0xF4));
                        FillRect(hdc, &row, activeBrush);
                        DeleteObject(activeBrush);
                    } else if (static_cast<int>(i) == g_hoverRow) {
                        const HBRUSH hover = CreateSolidBrush(dark
                            ? RGB(0x33, 0x33, 0x33) : RGB(0xE8, 0xE8, 0xE8));
                        FillRect(hdc, &row, hover);
                        DeleteObject(hover);
                    }
                    if (activeRow) {
                        // Accent bar on the left edge of the active row.
                        const HBRUSH accentBrush =
                            CreateSolidBrush(accent);
                        const RECT bar{rc.left, y, rc.left + 3, y + rowH};
                        FillRect(hdc, &bar, accentBrush);
                        DeleteObject(accentBrush);
                    }
                    const TocEntry& e = g_entries[i];
                    const int x = utils::scaleForDpi(6, g_tocWindow) +
                                  (e.level - 1) * scaledIndent();
                    SetTextColor(hdc, activeRow
                                     ? accent
                                     : (dark ? RGB(0xC8, 0xC8, 0xC8)
                                             : RGB(0x33, 0x33, 0x33)));
                    // Level-1 rows render semibold.
                    if (e.level == 1) {
                        SelectObject(hdc, boldFont);
                    }
                    RECT textRc{x, y, rc.right - utils::scaleForDpi(4, g_tocWindow),
                                y + rowH};
                    DrawTextW(hdc, e.title.c_str(), -1, &textRc,
                              DT_LEFT | DT_VCENTER | DT_SINGLELINE |
                                  DT_END_ELLIPSIS);
                    if (e.level == 1) {
                        SelectObject(hdc, baseFont);
                    }
                }
            }
            SelectObject(hdc, oldFont);
            DeleteObject(baseFont);
            DeleteObject(boldFont);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            const int row = rowFromY(GET_Y_LPARAM(lParam));
            if (row != g_hoverRow) {
                g_hoverRow = row;
                InvalidateRect(hwnd, nullptr, FALSE);
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            g_hoverRow = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP: {
            const int row = rowFromY(GET_Y_LPARAM(lParam));
            if (row >= 0 && row < static_cast<int>(g_entries.size())) {
                requestScrollToEntry(g_entries[static_cast<size_t>(row)]);
            }
            return 0;
        }
        case WM_VSCROLL: {
            // MDN: review2-flash P1 — the scrollbar finally works. Classic
            // line/page/thumb handling over the row list.
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const int page = rc.bottom - rc.top;
            const int old = g_scrollOffset;
            switch (LOWORD(wParam)) {
                case SB_LINEUP:   g_scrollOffset -= scaledRowHeight(); break;
                case SB_LINEDOWN: g_scrollOffset += scaledRowHeight(); break;
                case SB_PAGEUP:   g_scrollOffset -= page; break;
                case SB_PAGEDOWN: g_scrollOffset += page; break;
                case SB_TOP:      g_scrollOffset = 0; break;
                case SB_BOTTOM:
                    g_scrollOffset = static_cast<int>(g_entries.size()) *
                                     scaledRowHeight();
                    break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION: {
                    SCROLLINFO si{};
                    si.cbSize = sizeof(si);
                    si.fMask = SIF_TRACKPOS;
                    if (GetScrollInfo(hwnd, SB_VERT, &si)) {
                        g_scrollOffset = si.nTrackPos;
                    }
                    break;
                }
            }
            clampScrollOffset();
            if (g_scrollOffset != old) {
                SetScrollPos(hwnd, SB_VERT, g_scrollOffset, TRUE);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            // MDN: review2-flash P1 — wheel scrolls 3 rows per notch.
            // Fractional notches (high-resolution touchpads) accumulate:
            // integer division would drop them, so carry the remainder.
            static int s_wheelRemainder = 0;
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            s_wheelRemainder += delta;
            const int notches = s_wheelRemainder / WHEEL_DELTA;
            s_wheelRemainder -= notches * WHEEL_DELTA;
            const int old = g_scrollOffset;
            g_scrollOffset -= notches * 3 * scaledRowHeight();
            clampScrollOffset();
            if (g_scrollOffset != old) {
                SetScrollPos(hwnd, SB_VERT, g_scrollOffset, TRUE);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_KEYDOWN: {
            // MDN: review2-flash P1 — keyboard scrolling (focusable window
            // via WS_TABSTOP on creation). Arrows = line, PgUp/PgDn = page,
            // Home/End = list ends.
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const int page = rc.bottom - rc.top;
            const int old = g_scrollOffset;
            switch (wParam) {
                case VK_UP:    g_scrollOffset -= scaledRowHeight(); break;
                case VK_DOWN:  g_scrollOffset += scaledRowHeight(); break;
                case VK_PRIOR: g_scrollOffset -= page; break;
                case VK_NEXT:  g_scrollOffset += page; break;
                case VK_HOME:  g_scrollOffset = 0; break;
                case VK_END:
                    g_scrollOffset = static_cast<int>(g_entries.size()) *
                                     scaledRowHeight();
                    break;
                default: return 0;
            }
            clampScrollOffset();
            if (g_scrollOffset != old) {
                SetScrollPos(hwnd, SB_VERT, g_scrollOffset, TRUE);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void ensureTocClass() {
    if (g_tocClassRegistered) return;
    WNDCLASSW wc{};
    wc.style = 0;
    wc.lpfnWndProc = tocWndProc;
    wc.hInstance = pluginModuleHandle();
    wc.hCursor = LoadCursor(nullptr, IDC_HAND);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kTocClassName;
    g_tocClassRegistered = RegisterClassW(&wc) != 0;
}

} // namespace

void createTocPanel(HWND panel) {
    if (g_tocWindow != nullptr || panel == nullptr) return;
    ensureTocClass();
    g_tocWindow = CreateWindowExW(
        0, kTocClassName, L"", WS_CHILD | WS_VSCROLL | WS_TABSTOP, 0, 0, 0, 0,
        panel, nullptr,
        pluginModuleHandle(), nullptr);
    if (g_tocWindow == nullptr) {
        utils::Log::warn("toc panel: CreateWindowExW failed");
        return;
    }
    updateTocVisibility();
}

void destroyTocPanel() {
    if (g_tocWindow != nullptr) {
        DestroyWindow(g_tocWindow);
        g_tocWindow = nullptr;
    }
    g_entries.clear();
}

// MDN: review2-flash P2 — width is only reserved when the window EXISTS
// and the setting is on: layoutPanelChildren subtracts this from the
// webview; a failed create must not shrink the preview by a ghost 220px.
int tocPanelWidth() {
    return (g_tocWindow != nullptr && settings::current().tocEnabled)
                ? scaledTocWidth()
               : 0;
}

void layoutTocPanel(int panelWidth, int panelHeight) {
    if (g_tocWindow == nullptr) return;
    const bool show = settings::current().tocEnabled;
    const int width = show ? scaledTocWidth() : 0;
    // MDN: review2-flash P1 — the TOC must stop ABOVE the status strip (it
    // is created after the status bar and would otherwise cover its right
    // 220px, hiding the HTML stats). The panel's layout order is: bar
    // (left, full height) → status (bottom) → TOC (right, above status) →
    // webview (the rest).
    const int status =
        settings::current().statusBarEnabled ? statusBarHeight() : 0;
    const int height = panelHeight > status ? panelHeight - status : 0;
    MoveWindow(g_tocWindow, panelWidth - width, 0, width, height, TRUE);
    ShowWindow(g_tocWindow, show ? SW_SHOW : SW_HIDE);
    // Scrollbar range for the overflow (rows beyond the client height).
    if (show) {
        const int total =
            static_cast<int>(g_entries.size()) * scaledRowHeight();
        clampScrollOffset(); // entry count/height changed — re-clamp first
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        si.nMin = 0;
        si.nMax = total > 0 ? total - 1 : 0;
        si.nPage = static_cast<UINT>(panelHeight > 0 ? panelHeight : 1);
        si.nPos = g_scrollOffset;
        SetScrollInfo(g_tocWindow, SB_VERT, &si, TRUE);
    }
}

void updateTocVisibility() {
    if (g_tocWindow == nullptr) return;
    const bool show = settings::current().tocEnabled;
    ShowWindow(g_tocWindow, show ? SW_SHOW : SW_HIDE);
    if (show) {
        InvalidateRect(g_tocWindow, nullptr, TRUE);
    }
    const HWND panel = GetParent(g_tocWindow);
    if (panel != nullptr) {
        RECT rc{};
        GetClientRect(panel, &rc);
        // The panel's WM_SIZE lays out the webview around us.
        SendMessageW(panel, WM_SIZE, SIZE_RESTORED,
                     MAKELPARAM(rc.right - rc.left, rc.bottom - rc.top));
    }
}

void setTocEntries(const std::vector<TocEntry>& entries) {
    g_entries = entries;
    g_hoverRow = -1;
    g_scrollOffset = 0; // new document — reset the scroll
    if (g_tocWindow != nullptr) {
        InvalidateRect(g_tocWindow, nullptr, TRUE);
        // MDN: review2-flash P1 — refresh the scrollbar for the new list
        // length. The PANEL's client rect is the coordinate space of the
        // layout, not our own (a visible TOC's own rect is kTocWidth wide —
        // using it as panelWidth moved us to x=0 after every render).
        const HWND panel = GetParent(g_tocWindow);
        if (panel != nullptr) {
            RECT rc{};
            if (GetClientRect(panel, &rc)) {
                layoutTocPanel(rc.right - rc.left, rc.bottom - rc.top);
            }
        }
    }
    utils::Log::info("toc: " + std::to_string(g_entries.size()) + " headings");
}

bool tocPanelVisible() {
    return g_tocWindow != nullptr && settings::current().tocEnabled;
}

// MDN: §10 full — scroll-spy entry point: called by preview_panel when the
// JS core reports the active heading (sectionsChanged / previewScrolled
// carry it). Matches the slug against the current rows; the repaint is
// cheap (two rows at most change).
void setTocActiveSlug(const std::string& slug) {
    if (g_tocWindow == nullptr) {
        return;
    }
    int row = -1;
    if (!slug.empty()) {
        for (size_t i = 0; i < g_entries.size(); ++i) {
            if (g_entries[i].slug == slug) {
                row = static_cast<int>(i);
                break;
            }
        }
    }
    if (row == g_activeRow) {
        return;
    }
    g_activeRow = row;
    InvalidateRect(g_tocWindow, nullptr, FALSE);
}

// MDN: review2-flash P2 — see header (dark-mode switch repaint).
void refreshTocPanel() {
    if (g_tocWindow != nullptr) {
        InvalidateRect(g_tocWindow, nullptr, TRUE);
    }
}

} // namespace mn::render
