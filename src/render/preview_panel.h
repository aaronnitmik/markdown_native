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

// MDN: true when Notepad++ itself restored the docked panel from its
// config (PluginDlg isVisible="yes") while our g_visible flag was still
// false — the flag only tracks our own toggle command (user report: the
// checkmark and the toggle state were out of sync on startup).
bool panelRestoredByHost();

// MDN: adopt the host-restored panel as shown (sync g_visible + re-init
// WebView2 if its window was created hidden).
void adoptRestoredPanel();

// Panel window handle (null before createPanel).
HWND panelHandle();

// Called on NPPN_DARKMODECHANGED: repaint the fallback surface.
void applyDarkMode(bool dark);

// Called on NPPN_SHUTDOWN: destroy the panel and release everything.
void destroyPanel();

} // namespace mn::render
