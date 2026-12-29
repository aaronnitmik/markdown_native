// MarkdownNative — §10 Status bar implementation. A single WM_PAINT-drawn
// strip (no common controls: the panel owns its theming, AGENTS.md §10
// light/dark tokens #f3f3f3/#252525 — same approach as ButtonBar).
#include "render/status_bar.h"

#include <windows.h>

#include <cstdio>
#include <string>

#include "Scintilla.h"
#include "npp/npp_plugin_api.h"
#include "render/button_bar.h"
#include "render/preview_panel.h"
#include "render/webview2_loader.h"
#include "settings/settings_store.h"
#include "utils/dpi.h"
#include "utils/log.h"

namespace mn::render {

namespace {

constexpr wchar_t kStatusClassName[] = L"MarkdownNativeStatusBar";
constexpr int kStatusHeight = 20;
HWND g_statusWindow = nullptr; // declared early: the DPI helper below takes it

// MDN: review2-flash P1 — DPI-scaled strip height (utils/dpi.h): the fixed
// 20px became ~13 logical px on 150% monitors and clipped the stats text.
int scaledStatusHeight() {
    return utils::scaleForDpi(kStatusHeight, g_statusWindow);
}
bool g_statusClassRegistered = false;

struct HtmlStats {
    long characters = 0;
    long words = 0;
    long paragraphs = 0;
    bool selection = false;
};
HtmlStats g_htmlStats; // MDN: review2-flash P2 — kept for future readers
                       // (the paint path renders g_rightText directly).

// MDN: the right side keeps its last HTML stats across webview restarts —
// the JS core re-pushes them with the first sectionsChanged after boot.

std::string g_leftText = "Markdown: -";
std::string g_rightText = "HTML: -";

void repaintBar() {
    if (g_statusWindow == nullptr) return;
    InvalidateRect(g_statusWindow, nullptr, TRUE);
}

LRESULT CALLBACK statusWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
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
            // Separator line on top.
            const HPEN pen =
                CreatePen(PS_SOLID, 1, dark ? RGB(0x3A, 0x3A, 0x3A) : RGB(0xD9, 0xD9, 0xD9));
            const HPEN old = static_cast<HPEN>(SelectObject(hdc, pen));
            MoveToEx(hdc, rc.left, rc.top, nullptr);
            LineTo(hdc, rc.right, rc.top);
            SelectObject(hdc, old);
            DeleteObject(pen);
            // Text: the panel is UTF-16 at the boundary; the stats are ASCII
            // digits + the section marker, so the plain W API with a widen is
            // enough (utils::str would pull a dependency for nothing here).
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, dark ? RGB(0xC8, 0xC8, 0xC8) : RGB(0x44, 0x44, 0x44));
            // MDN: §10 full — tabular numerals: Segoe UI's tnum feature
            // keeps digits equal-width so the counters do not jitter while
            // typing (StackEdit status bars use monospaced stats too).
            const HFONT font = [] {
                const UINT dpi = utils::windowDpi(g_statusWindow);
                const int height = -MulDiv(12, static_cast<int>(dpi),
                                           USER_DEFAULT_SCREEN_DPI);
                return CreateFontW(height, 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                                   FALSE, DEFAULT_CHARSET,
                                   OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                                   L"Segoe UI");
            }();
            const HGDIOBJ oldFont = SelectObject(hdc, font);
            std::wstring left(g_leftText.begin(), g_leftText.end());
            std::wstring right(g_rightText.begin(), g_rightText.end());
            // MDN: review2-flash P2 — DT_END_ELLIPSIS: a long stats line
            // used to overflow the strip (TextOutW does not clip to width).
            RECT leftRc{0, 0, (rc.right - rc.left) / 2 - 4,
                        rc.bottom - rc.top};
            DrawTextW(hdc, left.c_str(), -1, &leftRc,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SIZE sz{};
            GetTextExtentPoint32W(hdc, right.c_str(), static_cast<int>(right.size()), &sz);
            RECT rightRc{(rc.right - rc.left) / 2, 0, rc.right - rc.left - 8,
                        rc.bottom - rc.top};
            DrawTextW(hdc, right.c_str(), -1, &rightRc,
                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE |
                          DT_END_ELLIPSIS);
            SelectObject(hdc, oldFont);
            DeleteObject(font);
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void ensureStatusClass() {
    if (g_statusClassRegistered) return;
    WNDCLASSW wc{};
    wc.style = 0;
    wc.lpfnWndProc = statusWndProc;
    wc.hInstance = pluginModuleHandle();
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kStatusClassName;
    g_statusClassRegistered = RegisterClassW(&wc) != 0;
}

} // namespace

void createStatusBar(HWND panel) {
    if (g_statusWindow != nullptr || panel == nullptr) return;
    ensureStatusClass();
    g_statusWindow = CreateWindowExW(
        0, kStatusClassName, L"", WS_CHILD, 0, 0, 0, 0, panel, nullptr,
        pluginModuleHandle(), nullptr);
    if (g_statusWindow == nullptr) {
        utils::Log::warn("status bar: CreateWindowExW failed");
        return;
    }
    updateStatusBarVisibility();
    updateMarkdownStats();
}

void destroyStatusBar() {
    if (g_statusWindow != nullptr) {
        DestroyWindow(g_statusWindow);
        g_statusWindow = nullptr;
    }
}

// MDN: review2-flash P2 — same ghost-space rule as tocPanelWidth(): the
// bottom 20px are reserved only when the window exists and is enabled.
int statusBarHeight() {
    return (g_statusWindow != nullptr && settings::current().statusBarEnabled)
                ? scaledStatusHeight()
               : 0;
}

void layoutStatusBar(int panelWidth, int panelHeight) {
    if (g_statusWindow == nullptr) return;
    const bool show = settings::current().statusBarEnabled;
    const int height = show ? scaledStatusHeight() : 0;
    // MDN: review2-flash P1 — the status strip spans the area RIGHT of the
    // ButtonBar (the bar is panel-high and would otherwise cover its left
    // 26px, including the "Markdown ..." stats). The panel's layout order
    // is: bar (left, full height) → status (bottom) → TOC (right) → webview.
    const int bar = buttonBarWidth();
    const int width = panelWidth > bar ? panelWidth - bar : 0;
    MoveWindow(g_statusWindow, bar, panelHeight - height, width, height, TRUE);
    ShowWindow(g_statusWindow, show ? SW_SHOW : SW_HIDE);
}

void updateStatusBarVisibility() {
    if (g_statusWindow == nullptr) return;
    const bool show = settings::current().statusBarEnabled;
    ShowWindow(g_statusWindow, show ? SW_SHOW : SW_HIDE);
    if (show) {
        repaintBar();
    }
    // The webview must shrink/grow; the panel's WM_SIZE does that on the
    // next size change, but the toggle should act immediately.
    const HWND panel = GetParent(g_statusWindow);
    if (panel != nullptr) {
        RECT rc{};
        GetClientRect(panel, &rc);
        layoutStatusBar(rc.right - rc.left, rc.bottom - rc.top);
        // Ask the panel to re-layout the webview (it owns the layout).
        SendMessageW(panel, WM_SIZE, SIZE_RESTORED,
                     MAKELPARAM(rc.right - rc.left, rc.bottom - rc.top));
    }
}

bool statusBarVisible() {
    return g_statusWindow != nullptr && settings::current().statusBarEnabled;
}

// MDN: review2-flash P1 — DPI change: WM_SIZE on the panel re-derives the
// scaled height; this only forces the repaint.
void handleStatusDpiChanged() {
    if (g_statusWindow != nullptr) {
        InvalidateRect(g_statusWindow, nullptr, TRUE);
    }
}

// MDN: review2-flash P2 — see header (dark-mode switch repaint).
void refreshStatusBar() {
    if (g_statusWindow != nullptr) {
        InvalidateRect(g_statusWindow, nullptr, TRUE);
    }
}

void updateMarkdownStats() {
    const HWND editor = npp::activeScintilla();
    if (editor == nullptr) {
        g_leftText = "Markdown: -";
        repaintBar();
        return;
    }
    const LRESULT length = npp::sciSend(SCI_GETLENGTH);
    const LRESULT selStart = npp::sciSend(SCI_GETSELECTIONSTART);
    const LRESULT selEnd = npp::sciSend(SCI_GETSELECTIONEND);
    const bool hasSel = selEnd > selStart;
    const LRESULT from = hasSel ? selStart : 0;
    const LRESULT to = hasSel ? selEnd : length;
    // bytes: UTF-8 bytes Scintilla stores (the document IS UTF-8).
    const long bytes = static_cast<long>(to - from);
    // words/lines over the range via Scintilla's own counters.
    long words = 0;
    long lines = static_cast<long>(npp::sciSend(SCI_GETLINECOUNT));
    if (hasSel) {
        lines = static_cast<long>(npp::sciSend(SCI_LINEFROMPOSITION, selEnd) -
                                 npp::sciSend(SCI_LINEFROMPOSITION, selStart)) + 1;
    }
    // Word count: pull the text once and scan it (documents are small; the
    // status bar must not schedule work).
    words = 0;
    if (to > from && to - from < 10 * 1024 * 1024) { // guard: >10MB skip words
        // Scintilla writes cpMax-cpMin bytes + a NUL terminator itself.
        std::string text(static_cast<size_t>(to - from) + 1, '\0');
        Sci_TextRangeFull range{};
        range.chrg.cpMin = static_cast<Sci_Position>(from);
        range.chrg.cpMax = static_cast<Sci_Position>(to);
        range.lpstrText = text.data();
        npp::sciSend(SCI_GETTEXTRANGEFULL, 0,
                     reinterpret_cast<LPARAM>(&range));
        bool inWord = false;
        // MDN: review2-flash P2 — scan exactly to-from bytes: the +1 NUL
        // terminator is not a separator, so a document ENDING in a
        // space/newline counted one phantom word.
        for (size_t i = 0; i < static_cast<size_t>(to - from); ++i) {
            const char c = text[i];
            const bool sep = c == ' ' || c == '\t' || c == '\n' || c == '\r';
            if (!sep && !inWord) ++words;
            inWord = !sep;
        }
    }
    // Ln/Col of the caret (always the caret, selection or not).
    const LRESULT pos = npp::sciSend(SCI_GETCURRENTPOS);
    const LRESULT line = npp::sciSend(SCI_LINEFROMPOSITION, pos) + 1;
    // Column in bytes is fine for the marker (Scintilla's SCI_GETCOLUMN).
    const LRESULT col = npp::sciSend(SCI_GETCOLUMN, pos) + 1;
    char buf[160]{};
    if (hasSel) {
        snprintf(buf, sizeof(buf),
                 "Markdown [selection]: %ld bytes, %ld words, %ld lines, Ln%ld/Col%ld",
                 bytes, words, lines, static_cast<long>(line),
                 static_cast<long>(col));
    } else {
        snprintf(buf, sizeof(buf),
                 "Markdown: %ld bytes, %ld words, %ld lines, Ln%ld/Col%ld",
                 bytes, words, lines, static_cast<long>(line),
                 static_cast<long>(col));
    }
    g_leftText = buf;
    repaintBar();
}

void updateHtmlStats(long characters, long words, long paragraphs, bool selection) {
    g_htmlStats = {characters, words, paragraphs, selection};
    char buf[160]{};
    if (selection) {
        snprintf(buf, sizeof(buf), "HTML [selection]: %ld characters, %ld words, %ld paragraphs",
                 characters, words, paragraphs);
    } else {
        snprintf(buf, sizeof(buf), "HTML: %ld characters, %ld words, %ld paragraphs",
                 characters, words, paragraphs);
    }
    g_rightText = buf;
    repaintBar();
}

} // namespace mn::render
