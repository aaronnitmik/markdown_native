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

// MDN: smooth scrolling toggle — browser switches are environment-creation
// options, so applying the new value restarts the preview webview (content
// pipeline + callbacks are re-registered; the host page reloads and the
// current document is re-pushed). Returns the effective smooth-scrolling
// state after the restart (the settings value); the only caller (the toggle
// command) logs the outcome instead of branching on it.
bool restartPreviewWebview();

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

// MDN: §10 — re-applies the full panel child layout (ButtonBar / webview /
// status bar / TOC) from the panel's current client rect. Public so the
// reader window can restore the docked geometry after re-parenting the
// webview back (it gets no WM_SIZE for that transition).
void previewPanelRelayout();

// MDN: cached dark-mode flag (set by applyDarkMode) — the ButtonBar painter
// in this module uses it for its light/dark tokens.
bool previewDarkMode();

// Called on NPPN_DARKMODECHANGED: repaint the fallback surface.
void applyDarkMode(bool dark);

// Called on NPPN_SHUTDOWN: destroy the panel and release everything.
void destroyPanel();

// MDN: backlog P1.4 — standalone HTML export. Asks the preview core to build
// the export document and write it to savePath (the path the user chose in
// the save dialog). The render lives in WebView2, so the panel must have been
// created (hidden is fine). Returns false when WebView2 is unavailable; true
// when the request was sent or deferred until the page finishes loading.
bool requestHtmlExport(const std::wstring& savePath);

// MDN: backlog P1.4 — opens the system print dialog for the current render
// (ICoreWebView2_16::ShowPrintUI / SYSTEM). Returns false when the preview is
// not ready or the runtime predates the API.
bool printPreview();

// MDN: called from contentPipelineOnPageReady once the host page booted and
// the pending setContent was flushed; sends a deferred export request.
void previewPanelOnPageReady();

} // namespace mn::render
