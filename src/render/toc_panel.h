// MarkdownNative — §10 TOC panel: the StackEdit Toc.vue equivalent — a
// clickable outline of the document's headings on the RIGHT edge of the
// preview panel. A click scrolls BOTH surfaces (AGENTS.md §2/§10): the
// preview animates to the heading's anchor (360 ms, §5.7) and the editor
// jumps its caret to the source line.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace mn::render {

struct TocEntry {
    int level = 1;       // 1..6
    int sourceLine = -1; // 0-based line of the heading in the source
    std::wstring title; // heading text (UTF-16 for the W APIs)
    std::string slug;   // pandoc anchor id (UTF-8; forwarded to the preview)
};

// Create/destroy the panel as a child of the preview panel (idempotent).
void createTocPanel(HWND panel);
void destroyTocPanel();

// §10 geometry: the TOC width (px). The panel lays out the webview to leave
// this much at the right when the TOC is enabled.
int tocPanelWidth();

// Lay the TOC out for the panel's client size.
void layoutTocPanel(int panelWidth, int panelHeight);

// Show/hide per the setting.
void updateTocVisibility();

// MDN: review2-flash P2 — invalidate for a repaint (theme switch): the
// painter reads previewDarkMode() at paint time.
void refreshTocPanel();

// Replace the entry list (parsed from the sectionsChanged "toc" tail by
// preview_panel). Empty list clears the panel ("No headings" placeholder).
void setTocEntries(const std::vector<TocEntry>& entries);

// MDN: §10 full — scroll-spy: mark the row of the heading the preview
// viewport is currently over (active highlight). `slug` matches a TocEntry
// slug; an empty/unknown slug clears the highlight.
void setTocActiveSlug(const std::string& slug);

// True when the panel is currently shown.
bool tocPanelVisible();

} // namespace mn::render
