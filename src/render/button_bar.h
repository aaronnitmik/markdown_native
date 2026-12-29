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
#ifndef MDN_RENDER_BUTTON_BAR_H_
#define MDN_RENDER_BUTTON_BAR_H_

#include <windows.h>

namespace mn::render {

// Create the bar as a child of the preview panel window. Idempotent.
void createButtonBar(HWND panel);

// Destroy the bar (panel teardown / WM_DESTROY).
void destroyButtonBar();

// Bar takes the left kButtonBarWidth px of the panel; callers must lay out
// the webview to the right of it.
int buttonBarWidth();

// Lay the bar out for the given panel client size (raises it above the
// WebView2 child windows too — they are created after the bar).
void layoutButtonBar(int panelWidth, int panelHeight);

// Repaint the toggle states (call after a settings toggle / dark-mode flip).
void refreshButtonBar();

} // namespace mn::render

#endif // MDN_RENDER_BUTTON_BAR_H_
