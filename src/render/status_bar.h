// MarkdownNative — §10 Status bar: a 20px strip at the bottom of the preview
// panel. Left: "Markdown [selection]: bytes, words, lines, Ln/Col" from the
// Scintilla buffer. Right: "HTML [selection]: characters, words, paragraphs"
// from the preview's previewStats message (sectionsChanged tail). When a
// selection exists in either surface, its statistics replace the totals
// (the [selection] marker lights up).
#pragma once

#include <windows.h>

#include <string>

namespace mn::render {

// Create/destroy the bar as a child of the preview panel (idempotent).
void createStatusBar(HWND panel);
void destroyStatusBar();

// §10 geometry: the strip height in px; the panel lays out the webview to
// leave this much at the bottom when the bar is enabled.
int statusBarHeight();

// Lay the bar out for the panel's client size (called from WM_SIZE).
void layoutStatusBar(int panelWidth, int panelHeight);

// Show/hide per the setting (WM_SIZE re-layout follows from the panel).
void updateStatusBarVisibility();

// MDN: review2-flash P2 — invalidate for a repaint (theme switch): the
// painter reads previewDarkMode() at paint time.
void refreshStatusBar();

// True when the strip is currently shown (setting + panel created).
bool statusBarVisible();

// Left side — Markdown statistics of the ACTIVE Scintilla buffer (totals or
// the selection when one exists). Called on SCN_UPDATEUI/SCN_MODIFIED paths
// and buffer activation; the numbers come from Scintilla messages, not from
// the (debounced) content pipeline: the bar must answer keystrokes at once.
void updateMarkdownStats();

// Right side — HTML statistics pushed by the JS core with sectionsChanged
// (previewStats: characters/words/paragraphs, totals or the preview
// selection when the core reported one).
void updateHtmlStats(long characters, long words, long paragraphs,
                     bool selection);

} // namespace mn::render
