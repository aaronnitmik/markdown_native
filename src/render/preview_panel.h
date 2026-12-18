// MarkdownNative — docked preview panel (M0: static placeholder HTML).
// The real StackEdit-port core (markdown-it, sections, scroll sync) arrives
// with M1; M0 proves the panel lifecycle: create, dock, show/hide, teardown.
#pragma once

#include <windows.h>

#include <string>

namespace mn::render {

// Creates the panel window (hidden). Returns false on failure.
bool createPanel();

// Shows/hides the docked panel.
void showPanel(bool show);
bool isPanelVisible();

// Panel window handle (null before createPanel).
HWND panelHandle();

// Called on NPPN_DARKMODECHANGED: repaint the fallback surface.
void applyDarkMode(bool dark);

// Called on NPPN_SHUTDOWN: destroy the panel and release everything.
void destroyPanel();

} // namespace mn::render
