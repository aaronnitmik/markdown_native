#include "main/plugin.h"

#include <windows.h>
#include <commdlg.h>

#include <cstring>
#include <cwchar>
#include <iterator>
#include <string>

#include "Notepad_plus_msgs.h"
#include "Scintilla.h"
#include "npp/npp_plugin_api.h"
#include "edit/paste_command.h"
#include "edit/table_command.h"
#include "highlight/editor_highlight.h"
#include "render/content_pipeline.h"
#include "render/export_html.h"
#include "render/preview_panel.h"
#include "settings/settings_store.h"
#include "utils/log.h"
#include "utils/str.h"

namespace mn::main {
namespace {

// [0] Toggle Preview (Ctrl+Alt+P), [1] sep, [2] Enable for Current File (Ctrl+Alt+M),
// [3] Synchronize Scrolling, [4] Paste as Markdown, [5] Auto-show Preview,
// [6] Format Table, [7] Export HTML..., [8] Print..., [9] Heading Folding,
// [10] sep, [11] About.
constexpr int kFuncCount = 12;
FuncItem g_funcItems[kFuncCount]{};
ShortcutKey g_togglePreviewShortcut{true, true, false, 'P'}; // Ctrl+Alt+P
ShortcutKey g_enableShortcut{true, true, false, 'M'};        // Ctrl+Alt+M

constexpr int kTogglePreviewIndex = 0;
constexpr int kEnableIndex = 2;
constexpr int kScrollSyncIndex = 3;
constexpr int kPasteAsMarkdownIndex = 4;
constexpr int kAutoShowPreviewIndex = 5;
// MDN: backlog P1.8 — GFM table reformat command, inserted after Auto-show
// Preview and before the closing separator so existing indices 0..5 are not
// renumbered (other agents add items in the same menu concurrently).
constexpr int kFormatTableIndex = 6;
// MDN: backlog P1.4 — export/print appended after Format Table so the existing
// indices 0..6 (owned by concurrent work on the same menu) are not renumbered.
constexpr int kExportHtmlIndex = 7;
constexpr int kPrintIndex = 8;
// MDN: backlog P1.2 — heading-based folding toggle, appended after Print so the
// existing indices 0..8 are not renumbered; the closing separator and About
// shift by one (kHeadingFoldingIndex + 1 / + 2).
constexpr int kHeadingFoldingIndex = 9;

// MDN: set to true in NPPN_READY. Notepad++ itself calls our toggle command
// BEFORE NPPN_READY when config.xml has PluginDlg isVisible="yes" (it
// restores docked panels in loadDockingParams via runPluginCommand). That
// host-restore call must respect our own INI flag, not blindly show.
bool g_ready = false;

// Effective HIGHLIGHTING state for the ACTIVE buffer: markdown buffer and
// no per-file off-switch (Ctrl+Alt+M). The PREVIEW itself now renders every
// buffer (non-markdown files render as-is, no placeholders).
bool featureActiveForActiveBuffer() {
    return settings::featureActiveFor(npp::currentFilePath(),
                                      npp::isMarkdownBuffer());
}

void updateEnableMenuCheck() {
    npp::nppSend(NPPM_SETMENUITEMCHECK,
                 funcItems()[kEnableIndex]._cmdID,
                 featureActiveForActiveBuffer() ? TRUE : FALSE);
}

void updateScrollSyncMenuCheck() {
    npp::nppSend(NPPM_SETMENUITEMCHECK,
                 funcItems()[kScrollSyncIndex]._cmdID,
                 settings::current().scrollSyncEnabled ? TRUE : FALSE);
}

void updateAutoShowMenuCheck() {
    npp::nppSend(NPPM_SETMENUITEMCHECK,
                 funcItems()[kAutoShowPreviewIndex]._cmdID,
                 settings::current().autoShowPreview ? TRUE : FALSE);
}

void updateHeadingFoldingMenuCheck() {
    npp::nppSend(NPPM_SETMENUITEMCHECK,
                 funcItems()[kHeadingFoldingIndex]._cmdID,
                 settings::current().headingFoldingEnabled ? TRUE : FALSE);
}

// MDN: backlog P1.3 — auto-show preview. Pure policy lives in
// settings::shouldAutoShow(); this wrapper adds the NPPN_READY guard and the
// side effects. Non-Markdown buffers never open the panel; leaving Markdown
// does not hide an open panel.
bool autoShowPreviewForActiveBuffer() {
    if (!g_ready) {
        return false;
    }
    if (!settings::shouldAutoShow(npp::isMarkdownBuffer(),
                                  settings::current().autoShowPreview,
                                  render::isPanelVisible())) {
        return false;
    }
    render::showPanel(true);
    npp::nppSend(NPPM_SETMENUITEMCHECK, funcItems()[kTogglePreviewIndex]._cmdID,
                 render::isPanelVisible() ? TRUE : FALSE);
    utils::Log::info("auto-show preview: panel shown for markdown buffer");
    return true;
}

} // namespace

// Public helpers used by beNotified below (kept out of the anonymous
// namespace so the exports section can reach them without friends).
bool featureActiveForActiveBufferPublic() {
    return featureActiveForActiveBuffer();
}

void updateMenuChecksPublic() {
    updateEnableMenuCheck();
    updateScrollSyncMenuCheck();
    updateAutoShowMenuCheck();
    updateHeadingFoldingMenuCheck();
}

bool autoShowPreviewForActiveBufferPublic() {
    return autoShowPreviewForActiveBuffer();
}

// MDN: flips the host-restore guard — beNotified is outside this namespace
// (extern "C" export), so it reaches the flag through this helper.
void markReady() {
    g_ready = true;
}

void fillFuncItems() {
    // [0] Toggle Preview — also the docked panel toggle (dlgID in DockedWidgetData).
    // Ctrl+Alt+P default (free in N++ default tables; remappable via native
    // Shortcut Mapper, conflicts resolved by N++ itself).
    wcscpy_s(g_funcItems[0]._itemName, L"Toggle Preview");
    g_funcItems[0]._pFunc = cmdTogglePreview;
    g_funcItems[0]._pShKey = &g_togglePreviewShortcut;

    // [1] separator
    g_funcItems[1]._pFunc = nullptr;

    // [2] Enable for Current File (Ctrl+Alt+M) — per-file force on/off.
    wcscpy_s(g_funcItems[2]._itemName, L"Enable for Current File");
    g_funcItems[2]._pFunc = cmdEnableForCurrentFile;
    g_funcItems[2]._pShKey = &g_enableShortcut;

    // [3] Synchronize Scrolling — editor <-> preview scroll sync toggle.
    wcscpy_s(g_funcItems[3]._itemName, L"Synchronize Scrolling");
    g_funcItems[3]._pFunc = cmdToggleScrollSync;

    // [4] Paste as Markdown — clipboard HTML (CF_HTML) converted to Markdown
    // and inserted in place of the selection/caret (backlog P1.9). The native
    // Notepad++ paste is untouched; this is a separate command.
    wcscpy_s(g_funcItems[kPasteAsMarkdownIndex]._itemName, L"Paste as Markdown");
    g_funcItems[kPasteAsMarkdownIndex]._pFunc = cmdPasteAsMarkdown;

    // [5] Auto-show Preview — open the panel when a Markdown buffer is
    // activated (backlog P1.3; persisted in INI, default off).
    wcscpy_s(g_funcItems[kAutoShowPreviewIndex]._itemName, L"Auto-show Preview");
    g_funcItems[kAutoShowPreviewIndex]._pFunc = cmdToggleAutoShowPreview;

    // [6] Format Table — reformat the GFM table under the caret/selection start
    // (backlog P1.8; no-op outside a table or outside Markdown buffers).
    wcscpy_s(g_funcItems[kFormatTableIndex]._itemName, L"Format Table");
    g_funcItems[kFormatTableIndex]._pFunc = cmdFormatTable;

    // [7] Export HTML... — render the active buffer to a standalone HTML file
    // (backlog P1.4; Works for any buffer, the preview renders everything).
    wcscpy_s(g_funcItems[kExportHtmlIndex]._itemName, L"Export HTML...");
    g_funcItems[kExportHtmlIndex]._pFunc = cmdExportHtml;

    // [8] Print... — system print dialog for the current render (backlog P1.4).
    wcscpy_s(g_funcItems[kPrintIndex]._itemName, L"Print...");
    g_funcItems[kPrintIndex]._pFunc = cmdPrint;

    // [9] Heading Folding — heading-based code folding toggle (backlog P1.2;
    // persisted in INI, default on). The checkmark reflects the setting.
    wcscpy_s(g_funcItems[kHeadingFoldingIndex]._itemName, L"Heading Folding");
    g_funcItems[kHeadingFoldingIndex]._pFunc = cmdToggleHeadingFolding;

    // [10] separator
    g_funcItems[kHeadingFoldingIndex + 1]._pFunc = nullptr;

    // [11] About
    wcscpy_s(g_funcItems[kHeadingFoldingIndex + 2]._itemName, L"About");
    g_funcItems[kHeadingFoldingIndex + 2]._pFunc = cmdAbout;
}

void cmdTogglePreview() {
    try {
        // MDN: host-restore path. N++ calls the toggle before NPPN_READY to
        // restore a panel that config.xml marks isVisible="yes". Our INI is
        // the source of truth for the user's last choice (loaded early in
        // setInfo): if the user closed the panel, ignore the host call —
        // the panel stays lazily unregistered and hidden.
        if (!g_ready && !mn::settings::current().previewPanelVisible) {
            return;
        }
        const bool show = !render::isPanelVisible();
        render::showPanel(show);
        // showPanel persists the visibility to the INI (lazy registration on
        // the next start prevents reopening a hidden panel).
        npp::nppSend(NPPM_SETMENUITEMCHECK, funcItems()[kTogglePreviewIndex]._cmdID,
                     show ? TRUE : FALSE);
    } catch (...) {
        utils::Log::error("cmdTogglePreview: exception swallowed");
    }
}

void cmdEnableForCurrentFile() {
    try {
        // Toggle: forced-on → forced-off → auto (clear) — cycle keeps the
        // surprise factor low and always reachable via one shortcut.
        const std::wstring path = npp::currentFilePath();
        if (path.empty()) {
            return;
        }
        const int current = settings::perFileOverride(path);
        // MDN: cycle auto → forced-on/off (the opposite of the default) →
        // forced-off/on → back to auto. The old code only ever flipped 0/1 and
        // never cleared the override back to "follow the .md default".
        const bool autoDefault = npp::isMarkdownBuffer();
        int next;
        if (current < 0) {
            // No override yet: force the opposite of the automatic default.
            next = autoDefault ? 0 : 1;
        } else if ((current == 1) != autoDefault) {
            // Forced state differs from the default: flip to the default's
            // explicit override.
            next = (current == 1) ? 0 : 1;
        } else {
            // Forced state equals the default: clear the override.
            next = -1;
        }
        settings::setPerFileOverride(path, next);
        const bool nowActive = settings::featureActiveFor(path, autoDefault);
        utils::Log::info(std::string("feature toggle for ") +
                         utils::wideToUtf8(path) + ": " + (nowActive ? "on" : "off"));
        // Apply to highlighting immediately (setHighlightEnabled restyles
        // the editor window on enable and restores the buffer lexer on
        // disable — the hotkey's visible effect, user requirement).
        // MDN: no isMarkdownBuffer() gate here — the override itself is the
        // user's explicit "treat this file as markdown" command, so it must
        // work for a .txt holding markdown content too (the
        // native view mode could not be enabled on such files).
        highlight::setHighlightEnabled(nowActive);
        if (nowActive) {
            highlight::restyleDocument();
            render::contentPipelinePushDocument(true);
        }
        updateEnableMenuCheck();
    } catch (...) {
        utils::Log::error("cmdEnableForCurrentFile: exception swallowed");
    }
}

void cmdToggleScrollSync() {
    try {
        settings::currentMutable().scrollSyncEnabled =
            !settings::currentMutable().scrollSyncEnabled;
        settings::save();
        updateScrollSyncMenuCheck();
        utils::Log::info(std::string("scroll sync ") +
                         (settings::current().scrollSyncEnabled ? "enabled" : "disabled"));
    } catch (...) {
        utils::Log::error("cmdToggleScrollSync: exception swallowed");
    }
}

void cmdToggleAutoShowPreview() {
    try {
        settings::currentMutable().autoShowPreview =
            !settings::currentMutable().autoShowPreview;
        settings::save();
        updateAutoShowMenuCheck();
        utils::Log::info(std::string("auto-show preview ") +
                         (settings::current().autoShowPreview ? "enabled" : "disabled"));
    } catch (...) {
        utils::Log::error("cmdToggleAutoShowPreview: exception swallowed");
    }
}

void cmdToggleHeadingFolding() {
    try {
        settings::currentMutable().headingFoldingEnabled =
            !settings::currentMutable().headingFoldingEnabled;
        settings::save();
        updateHeadingFoldingMenuCheck();
        utils::Log::info(std::string("heading folding ") +
                         (settings::current().headingFoldingEnabled ? "enabled" : "disabled"));
        // Restyle the active buffer so the fold levels / margin change takes
        // effect immediately. Same gate as every other restyle call site: the
        // restyle (and folding) only applies to a buffer highlighted by us.
        if (featureActiveForActiveBuffer()) {
            highlight::restyleDocument();
        }
    } catch (...) {
        utils::Log::error("cmdToggleHeadingFolding: exception swallowed");
    }
}

void cmdPasteAsMarkdown() {
    // Clipboard + Scintilla integration lives in edit/paste_command.cpp; the
    // command is gated to Markdown buffers and runs in one undo action there.
    try {
        edit::cmdPasteAsMarkdown();
    } catch (...) {
        utils::Log::error("cmdPasteAsMarkdown: exception swallowed");
    }
}

void cmdFormatTable() {
    // GFM table reformatting (backlog P1.8). Scintilla integration lives in
    // edit/table_command.cpp; pure logic in edit/table_format.cpp.
    try {
        edit::cmdFormatTable();
    } catch (...) {
        utils::Log::error("cmdFormatTable: exception swallowed");
    }
}

void cmdExportHtml() {
    // MDN: backlog P1.4 — render the active buffer to a standalone HTML file.
    // The render lives in WebView2, so make sure the preview panel exists even
    // when the user never opened it (hidden panel is fine; the preview renders
    // every buffer).
    try {
        if (!render::createPanel()) {
            utils::Log::error("export: cannot create the preview panel");
            return;
        }
        // Default name: the buffer path with its extension replaced by .html;
        // an unsaved buffer yields "Untitled.html" (the dialog picks the
        // current directory). defaultExportName returns the full path for a
        // saved buffer, keeping the buffer's directory.
        const std::wstring defaultName = render::defaultExportName(npp::currentFilePath());
        wchar_t fileBuffer[1024]{};
        wcsncpy_s(fileBuffer, defaultName.c_str(), _TRUNCATE);
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = npp::g_nppData._nppHandle;
        ofn.lpstrFilter = L"HTML files (*.html)\0*.html\0All files (*.*)\0*.*\0";
        ofn.nFilterIndex = 1;
        ofn.lpstrFile = fileBuffer;
        ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuffer));
        ofn.lpstrDefExt = L"html";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
        if (GetSaveFileNameW(&ofn) == FALSE) {
            utils::Log::info("export: save dialog cancelled");
            return;
        }
        const std::wstring savePath = fileBuffer;
        utils::Log::info("export: selected " + utils::wideToUtf8(savePath));
        // MDN: render the latest buffer text first: the C++ 10 ms debounce may
        // still be pending, and the preview pauses >2 MB documents until an
        // on-demand render — export must always capture the current content.
        render::contentPipelineRenderOnDemand();
        if (!render::requestHtmlExport(savePath)) {
            utils::Log::warn("export: preview is not ready; nothing exported");
            MessageBoxW(npp::g_nppData._nppHandle,
                        L"The preview is not available yet. Try again in a moment.",
                        L"MarkdownNative", MB_OK | MB_ICONINFORMATION);
        }
    } catch (...) {
        utils::Log::error("cmdExportHtml: exception swallowed");
    }
}

void cmdPrint() {
    // MDN: backlog P1.4 — system print dialog for the current render.
    try {
        if (!render::createPanel()) {
            utils::Log::error("print: cannot create the preview panel");
            return;
        }
        // MDN: same as export — make sure the current buffer text is rendered
        // before the dialog opens.
        render::contentPipelineRenderOnDemand();
        if (!render::printPreview()) {
            utils::Log::warn("print: preview is not ready; dialog not shown");
            MessageBoxW(npp::g_nppData._nppHandle,
                        L"The preview is not available yet. Try again in a moment.",
                        L"MarkdownNative", MB_OK | MB_ICONINFORMATION);
        }
    } catch (...) {
        utils::Log::error("cmdPrint: exception swallowed");
    }
}

void cmdAbout() {
    try {
        MessageBoxW(npp::g_nppData._nppHandle,
                    L"MarkdownNative 0.6.11\n"
                    L"WYSIWYG Markdown editor for Notepad++\n"
                    L"Display core: StackEdit port (Apache-2.0)\n"
                    L"https://github.com/benweet/stackedit",
                    L"MarkdownNative", MB_OK | MB_ICONINFORMATION);
    } catch (...) {
        utils::Log::error("cmdAbout: exception swallowed");
    }
}

FuncItem* funcItems() { return g_funcItems; }
int funcItemCount() { return kFuncCount; }
int togglePreviewFuncIndex() { return kTogglePreviewIndex; }

} // namespace mn::main

// =============================================================================
// Notepad++ plugin exports. All __cdecl.
// =============================================================================

extern "C" __declspec(dllexport) void setInfo(NppData notepadPlusData) {
    mn::npp::g_nppData = notepadPlusData;
    // MDN: early INI load — N++ may call cmdTogglePreview (host restore from
    // config.xml PluginDlg isVisible="yes") BEFORE NPPN_READY, and that path
    // must know the persisted visibility. NPPM_GETPLUGINSCONFIGDIR works as
    // soon as _nppHandle is set. NPPN_READY loads settings again (idempotent).
    mn::settings::load(mn::npp::pluginConfigDir());
    mn::main::fillFuncItems();
}

extern "C" __declspec(dllexport) const wchar_t* getName() {
    return L"MarkdownNative";
}

extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* nbFunctions) {
    if (nbFunctions != nullptr) {
        *nbFunctions = mn::main::funcItemCount();
    }
    return mn::main::funcItems();
}

extern "C" __declspec(dllexport) void beNotified(SCNotification* notify) {
    try {
        if (notify == nullptr) {
            return;
        }
        switch (notify->nmhdr.code) {
        case NPPN_READY: {
            // Real initialization (DllMain stays minimal).
            const std::wstring cfgDir = mn::npp::pluginConfigDir();
            mn::settings::load(cfgDir);
            // MDN: log is off by default in Release; opt-in
            // via INI LogEnabled=1 (was hardcoded true).
            mn::utils::Log::init(cfgDir, mn::settings::current().logEnabled);
            // host-restore calls before this are ignored per INI
            mn::main::markReady();
            // MDN: initial theme — the preview must start in the editor's
            // dark/light mode (NPPN_DARKMODECHANGED only fires on changes).
            mn::render::applyDarkMode(
                mn::npp::nppSend(NPPM_ISDARKMODEENABLED, 0, 0) == TRUE);
            // MDN: lazy panel registration (the panel came back
            // visible on every N++ start even after closing it). Root cause:
            // registering a docked tab in a hidden container makes N++ show
            // the container (viewDockedWidget → doDialog(), willBeShown=true
            // default) regardless of config.xml isVisible="no". Fix: create
            // the panel at startup only when our own INI flag says it was
            // visible; otherwise the first Toggle Preview registers it.
            if (mn::settings::current().previewPanelVisible) {
                mn::render::createPanel();
            }
            mn::render::contentPipelineStart();
            // MDN: subscribe to SCN_MODIFIED with insert/delete flags —
            // N++ forwards only a subset by default.
            mn::npp::nppSend(NPPM_ADDSCNMODIFIEDFLAGS, 0,
                             SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT);
            // MDN: the file opened from the command line activated BEFORE
            // NPPN_READY — push it now so the first paint is not missed.
            // The earlier NPPN_BUFFERACTIVATED ran with no settings loaded
            // (and its restyle went nowhere) — restyle here too: without
            // this the editor-window highlighting (the hotkey's visible
            // effect) never applied on startup.
            // MDN: the preview renders EVERY buffer (non-
            // markdown files are rendered as-is, no placeholders). The
            // editor highlighting follows the per-file switch: markdown
            // buffers by default, any buffer the user forced on (Ctrl+Alt+M).
            mn::render::contentPipelinePushDocument(true);
            if (mn::main::featureActiveForActiveBufferPublic()) {
                mn::highlight::setHighlightEnabled(true);
                mn::highlight::restyleDocument();
            }
            // MDN: the host may restore the panel visibility itself
            // (config.xml PluginDlg isVisible="yes") for the case where we
            // did register at startup; adopt that state. With lazy
            // registration (previewPanelVisible=false) there is no tab to
            // restore and this stays a no-op.
            if (mn::render::panelRestoredByHost()) {
                mn::render::adoptRestoredPanel();
            }
            // MDN: backlog P1.3 — a Markdown file opened from the command
            // line activated BEFORE NPPN_READY, so its BUFFERACTIVATED
            // auto-show was skipped by the g_ready guard. Apply the same
            // check now that settings are loaded and the panel may register.
            mn::main::autoShowPreviewForActiveBufferPublic();
            mn::npp::nppSend(NPPM_SETMENUITEMCHECK,
                             mn::main::funcItems()[mn::main::togglePreviewFuncIndex()]._cmdID,
                             mn::render::isPanelVisible() ? TRUE : FALSE);
            mn::main::updateMenuChecksPublic();
            break;
        }
        case NPPN_DARKMODECHANGED: {
            const BOOL dark = static_cast<BOOL>(
                mn::npp::nppSend(NPPM_ISDARKMODEENABLED, 0, 0));
            mn::render::applyDarkMode(dark == TRUE);
            mn::highlight::refreshPalette();
            break;
        }
        case NPPN_BUFFERACTIVATED:
            // MDN: if the host restored the panel after NPPN_READY (tab
            // registered at startup, config.xml isVisible="yes"), adopt the
            // shown state (sync g_visible + menu check). No-op when the
            // panel was never registered (lazy registration).
            if (mn::render::panelRestoredByHost()) {
                mn::render::adoptRestoredPanel();
                mn::npp::nppSend(
                    NPPM_SETMENUITEMCHECK,
                    mn::main::funcItems()[mn::main::togglePreviewFuncIndex()]._cmdID,
                    TRUE);
            }
            // MDN: backlog P1.3 — auto-show the preview when a Markdown
            // buffer becomes active (tab switch or file open) and the
            // setting is on. Non-Markdown buffers never open the panel, and
            // leaving Markdown does not hide one that is already open.
            mn::main::autoShowPreviewForActiveBufferPublic();
            // MDN: new document in focus — push it instantly. The preview
            // renders EVERY buffer (non-markdown files render
            // as-is through the markdown pipeline — no placeholders).
            // The editor highlighting follows the per-file switch: on for
            // markdown buffers by default, and for ANY buffer the user
            // forced on with Ctrl+Alt+M (a .txt holding
            // markdown content could not enable the native view mode —
            // the isMarkdownBuffer() gate ignored the manual override).
            // MDN: Fix 5 (review-ergo-5 blocker 3) — a buffer switch resets
            // the non-UTF-8 notice gate: re-activating an ANSI buffer must
            // re-send the notice (the preview used to keep the previous
            // buffer's HTML on screen).
            mn::render::contentPipelineOnBufferActivated();
            mn::render::contentPipelinePushDocument(true);
            if (mn::main::featureActiveForActiveBufferPublic()) {
                mn::highlight::setHighlightEnabled(true);
                mn::highlight::restyleDocument();
            } else {
                mn::highlight::setHighlightEnabled(false);
            }
            mn::main::updateMenuChecksPublic();
            break;
        case NPPN_WORDSTYLESUPDATED:
            mn::highlight::refreshPalette();
            break;
        case NPPN_LANGCHANGED:
            // MDN: audit fix — the language can change AWAY from Markdown
            // (user picks "Normal Text"): highlighting must then be RELEASED,
            // not only applied. setHighlightEnabled(false) releases the styled
            // control (restores the host lexer); the old code only restyled
            // when the feature stayed active, so stale markdown styles
            // survived on a buffer that is no longer Markdown.
            mn::highlight::setHighlightEnabled(
                mn::main::featureActiveForActiveBufferPublic());
            mn::main::updateMenuChecksPublic();
            break;
        case NPPN_GLOBALMODIFIED:
            // MDN: Replace All in N++ ≥ 8.6.5 doesn't produce SCN_MODIFIED
            // for plugins — NPPN_GLOBALMODIFIED covers it.
            // The preview renders every buffer.
            mn::render::contentPipelineOnEditorChanged();
            if (mn::main::featureActiveForActiveBufferPublic()) {
                mn::highlight::restyleDocument();
            }
            break;
        case NPPN_FILESAVED:
            // MDN: documents above kLargeFileLimitBytes render
            // on demand (Ctrl+S / button); saving is the on-demand trigger.
            // MDN: audit fix (gate) — the render used to fire for EVERY
            // saved buffer (any language, any size). The on-demand path only
            // exists for LARGE MARKDOWN documents: small ones are already
            // live-rendered, and a .txt/.cpp save pushed its whole text
            // through the JSON pipeline for nothing.
            if (mn::main::featureActiveForActiveBufferPublic()) {
                mn::render::contentPipelineRenderOnDemand();
            }
            break;
        case SCN_MODIFIED:
            // MDN: editor content changed (SCN_MODIFIED arrives after
            // NPPM_ADDSCNMODIFIEDFLAGS registration).
            // MDN: audit fix — in a split view the notification is forwarded
            // for BOTH views; only the ACTIVE one holds the buffer the user
            // edits (and pushTextToPreview reads the active view). Editing in
            // one pane used to pick up the other pane's idle view as the
            // "changed" one, restyling/rendering the wrong document.
            // (hwndFrom is void* in our vendored Scintilla.h — compare the
            // pointer values, no cast needed for inequality.)
            if (notify->nmhdr.hwndFrom != nullptr &&
                notify->nmhdr.hwndFrom != mn::npp::activeScintilla()) {
                break;
            }
            if ((notify->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) != 0) {
                mn::render::contentPipelineOnEditorChanged();
                // M5: restyle after each edit — cheap single-pass scanner
                // (docs ≤ the 2 MB render limit; the preview debounce gives
                // the same cadence as StackEdit's typing feedback).
                if (mn::main::featureActiveForActiveBufferPublic()) {
                    mn::highlight::restyleDocument();
                }
            }
            break;
        case SCN_UPDATEUI:
            // MDN: N++ does NOT forward SCN_UPDATEUI to plugins (verified
            // live: external SCI_SETFIRSTVISIBLELINE produced no beNotified
            // call). The scroll sync polls on the 16 ms pipeline timer
            // instead (content_pipeline.cpp timerProc → scrollSyncOnEditorScroll).
            break;
        case NPPN_SHUTDOWN:
            mn::render::contentPipelineStop();
            mn::render::destroyPanel();
            mn::utils::Log::shutdown();
            break;
        default:
            break;
        }
    } catch (...) {
        mn::utils::Log::error("beNotified: exception swallowed");
    }
}

extern "C" __declspec(dllexport) LRESULT messageProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    // Must stay fast: called for every message of every plugin.
    try {
        (void)msg;
        (void)wParam;
        (void)lParam;
    } catch (...) {
        // never let an exception escape into Notepad++
    }
    return 0;
}

extern "C" __declspec(dllexport) BOOL isUnicode() {
    return TRUE;
}
