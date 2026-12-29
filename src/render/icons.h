// MDN: §10 full implementation — vector icon drawing for the preview panel
// chrome (ButtonBar) and the N++ main toolbar button.
//
// Replaces the Segoe UI Symbol glyphs (▤ ☷ ⌖ ⇅ ≡ ☰ …) whose stroke weight
// varies wildly per codepoint and which rendered "scary". The icons are
// material-outline style paths drawn with GDI+ GraphicsPath: crisp on any
// DPI (the path is scaled to the target size, not blitted from a bitmap),
// single stroke weight, self-themed (the caller sets the pen color).
//
// No new third-party dependency: GDI+ is inbox (gdiplus.dll, Win10/11),
// linked explicitly (gdiplus.lib). RAII: GdiplusStartup once per process
// (lazy, in iconsEnsureGdiplus), shutdown is skipped on purpose — the
// plugin lives as long as the N++ process and GDI+ must stay available
// until the very last paint (NPPN_SHUTDOWN order is not guaranteed).
#pragma once

#include <windows.h>

namespace mn::render {

// Icon ids (ButtonBar order, §10). Keep in sync with button_bar.cpp.
enum class IconId {
    PanelToggle,  // "Show Preview Panel" — rect split by a vertical line
    ReaderMode,   // open book
    FocusMode,    // crosshair
    ScrollSync,   // two opposite arrows
    StatusBar,    // text lines with a bold bottom line
    Toc,          // indented table-of-contents lines
    ExportHtml,   // down arrow onto a base line
    Print,        // printer outline
};

// One-time GDI+ init (idempotent, thread = UI thread only). Returns false
// when GDI+ is unavailable (caller falls back to the old glyph painting).
bool iconsGdiplusAvailable();

// Draw `id` centered in the (left, top, size × size) square, stroke color
// `color`, pen width relative to size. GDI+ must be available.
void drawIcon(HDC hdc, IconId id, int left, int top, int size, COLORREF color);

// Build a 32-bpp ARGB HICON of `id` for the N++ main toolbar
// (NPPM_ADDTOOLBARICON_FORDARKMODE). `size` is the square edge in px
// (N++ toolbars use 16 at 96 DPI; scale with utils::scaleForDpi).
// The caller owns the HICON (DestroyIcon).
HICON createToolbarIcon(IconId id, int size, COLORREF strokeColor,
                        COLORREF backgroundColor);

} // namespace mn::render
