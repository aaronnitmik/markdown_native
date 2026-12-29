// MarkdownNative — settings store (INI in the plugin config directory).
// Section [Settings]: global feature toggles. Section [PerFile]: explicit
// enable/disable overrides keyed by the lowercase full file path ("1" = on,
// "0" = off; absent = follow the automatic .md default).
// Setting names use ASCII; per-file keys are paths.
#pragma once

#include <string>

namespace mn::settings {

struct Settings {
    bool scrollSyncEnabled = true; // preview <-> editor scroll synchronization
    // Preview panel visibility across restarts. Own INI flag instead of the
    // N++ config.xml PluginDlg isVisible: registering a docked tab in a hidden
    // container makes N++ show the container on registration (viewDockedWidget
    // calls doDialog() with willBeShown=true default), which would resurrect
    // the panel on every start. Lazy registration: NPPN_READY creates the
    // panel only when this flag is true.
    bool previewPanelVisible = true;
    // Diagnostic log (off by default in Release).
    bool logEnabled = false;
    // Backlog P1.3: show the preview panel automatically when a Markdown
    // buffer is activated, if the panel is currently hidden. Non-Markdown
    // buffers never open the panel; leaving Markdown does not hide it.
    bool autoShowPreview = false;
    // Backlog P1.2: heading-based code folding (fold margin, per-heading
    // sections). Default ON; when turned off the fold levels are reset and the
    // fold margin is hidden again.
    bool headingFoldingEnabled = true;
    // Smooth scrolling in the preview panel: passed to the WebView2
    // environment as --enable-smooth-scrolling (Chromium's animated wheel
    // scrolling). Read ONCE at environment creation; toggling at runtime
    // restarts the preview webview (a new environment is required).
    bool smoothScrollingEnabled = true;
    // MDN: §10 view-mode switches (ButtonBar + menu, StackEdit equivalents).
    // Reader Mode re-parents the preview into a floating borderless window.
    bool readerModeEnabled = false;
    // Focus Mode keeps the caret vertically centered via
    // SCI_SETYCARETPOLICY (StackEdit focus/typewriter scrolling).
    bool focusModeEnabled = false;
    // Status bar strip at the bottom of the preview panel (Markdown/HTML
    // statistics). §10: 20px, hidden when off.
    bool statusBarEnabled = true;
    // Table of contents side map in the preview panel (§10 TOC toggle).
    bool tocEnabled = true;
};

// Loads the INI (defaults when missing/corrupt). Call once on NPPN_READY
// after the config directory is known.
void load(const std::wstring& configDir);

// Persists the current state to the INI.
void save();

// Effective state (load() must have run; otherwise defaults).
const Settings& current();

// Mutable access for toggle commands (call save() afterwards).
Settings& currentMutable();

// Per-file override for the plugin feature (highlighting + preview feed).
// Returns: 1 = forced on, 0 = forced off, -1 = no override (auto: .md = on).
int perFileOverride(const std::wstring& filePath);

// Sets/clears the per-file override and saves.
void setPerFileOverride(const std::wstring& filePath, int value);

// True when the plugin features should be active for this file:
// override when present, otherwise the automatic markdown default.
bool featureActiveFor(const std::wstring& filePath, bool isMarkdown);

// Backlog P1.3 auto-show policy (pure, unit-tested): show the preview iff the
// activated buffer is Markdown, the AutoShowPreview setting is enabled, and
// the panel is currently hidden. Non-Markdown buffers never open the panel.
bool shouldAutoShow(bool isMarkdownBuffer, bool settingEnabled, bool panelCurrentlyVisible);

} // namespace mn::settings
