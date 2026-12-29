// MarkdownNative — §10 Reader mode: the preview in a floating frameless
// window (Notepad++'s editor pane cannot be hidden, so reader mode floats
// the preview ABOVE it; AGENTS.md adaptation table). Esc returns the
// preview to the dock.
#pragma once

#include <windows.h>

#include <string>

namespace mn::render {

// True while the floating reader window exists (session state; the setting
// itself is session-only, see settings_store).
bool readerWindowActive();

// Creates the floating window and re-parents the WebView2 into it. Idempotent
// when already active. Returns false when the panel/webview is unavailable.
bool enterReaderMode();

// Destroys the floating window and re-parents the WebView2 back into the
// docked panel. Safe to call when not in reader mode (no-op).
void exitReaderMode();

// MDN: review2-flash P1 — the render layer's exit paths (Esc inside the
// webview, WM_CLOSE on the reader window, webview restart/shutdown) cannot
// reach the plugin menu directly. They register this callback; the main
// layer uses it to clear the readerModeEnabled setting, update the menu
// checkmark and repaint the ButtonBar, keeping all three surfaces in sync
// with the actual window state. Set to nullptr to unregister.
void setReaderExitCallback(void (*callback)());

// True when the Scintilla caret-following (focus) mode is on for the
// active editor — mirrors §10 Focus mode. Implemented here because the
// policy state lives with the reader window module (applied per-editor).
bool focusModeActive();

// Applies (or clears) the focus-mode caret policy on the ACTIVE Scintilla:
// CARET_SLOP | CARET_EVEN | CARET_STRICT with the caret centered (StackEdit's
// cursor focus ratio 1 vs the usual 0.15, AGENTS.md §10).
void applyFocusMode(bool enabled);

} // namespace mn::render
