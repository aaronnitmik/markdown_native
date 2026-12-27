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
