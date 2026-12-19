#include "main/plugin.h"

#include <windows.h>

#include <cstring>
#include <string>

#include "Notepad_plus_msgs.h"
#include "Scintilla.h"
#include "npp/npp_plugin_api.h"
#include "highlight/editor_highlight.h"
#include "render/content_pipeline.h"
#include "render/preview_panel.h"
#include "settings/settings_store.h"
#include "utils/log.h"
#include "utils/str.h"

namespace mn::main {
namespace {

// [0] Toggle Preview, [1] sep, [2] Enable for Current File (Ctrl+Alt+M),
// [3] Synchronize Scrolling, [4] sep, [5] About.
constexpr int kFuncCount = 6;
FuncItem g_funcItems[kFuncCount]{};
ShortcutKey g_enableShortcut{true, true, false, 'M'}; // Ctrl+Alt+M

constexpr int kTogglePreviewIndex = 0;
constexpr int kEnableIndex = 2;
constexpr int kScrollSyncIndex = 3;

// Effective feature state for the ACTIVE buffer (per-file override or the
// automatic .md default). Central helper so menu, pipeline and highlighting
// agree (on for .md by default, off otherwise, force-toggle).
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

} // namespace

// Public helpers used by beNotified below (kept out of the anonymous
// namespace so the exports section can reach them without friends).
bool featureActiveForActiveBufferPublic() {
    return featureActiveForActiveBuffer();
}

void updateMenuChecksPublic() {
    updateEnableMenuCheck();
    updateScrollSyncMenuCheck();
}

void fillFuncItems() {
    // [0] Toggle Preview — also the docked panel toggle (dlgID in DockedWidgetData).
    wcscpy_s(g_funcItems[0]._itemName, L"Toggle Preview");
    g_funcItems[0]._pFunc = cmdTogglePreview;

    // [1] separator
    g_funcItems[1]._pFunc = nullptr;

    // [2] Enable for Current File (Ctrl+Alt+M) — per-file force on/off.
    wcscpy_s(g_funcItems[2]._itemName, L"Enable for Current File");
    g_funcItems[2]._pFunc = cmdEnableForCurrentFile;
    g_funcItems[2]._pShKey = &g_enableShortcut;

    // [3] Synchronize Scrolling — editor <-> preview scroll sync toggle.
    wcscpy_s(g_funcItems[3]._itemName, L"Synchronize Scrolling");
    g_funcItems[3]._pFunc = cmdToggleScrollSync;

    // [4] separator
    g_funcItems[4]._pFunc = nullptr;

    // [5] About
    wcscpy_s(g_funcItems[5]._itemName, L"About");
    g_funcItems[5]._pFunc = cmdAbout;
}

void cmdTogglePreview() {
    try {
        const bool show = !render::isPanelVisible();
        render::showPanel(show);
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
        const bool wasActive = settings::featureActiveFor(path, npp::isMarkdownBuffer());
        int next;
        if (current < 0) {
            // No override yet: first press flips the automatic default.
            next = wasActive ? 0 : 1;
        } else {
            // Override present: flip it.
            next = current == 1 ? 0 : 1;
        }
        settings::setPerFileOverride(path, next);
        const bool nowActive = next == 1;
        utils::Log::info(std::string("feature toggle for ") +
                         utils::wideToUtf8(path) + ": " + (nowActive ? "on" : "off"));
        // Apply to highlighting immediately (setHighlightEnabled restyles
        // the editor window on enable and restores the buffer lexer on
        // disable — the hotkey's visible effect, user requirement);
        // refresh the preview content on enable.
        highlight::setHighlightEnabled(nowActive && npp::isMarkdownBuffer());
        if (nowActive) {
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

void cmdAbout() {
    try {
        MessageBoxW(npp::g_nppData._nppHandle,
                    L"MarkdownNative 0.2.0\n"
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
            mn::utils::Log::init(cfgDir, true);
            mn::settings::load(cfgDir);
            mn::render::createPanel();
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
            if (mn::main::featureActiveForActiveBufferPublic()) {
                mn::render::contentPipelinePushDocument(true);
                // MDN: the pre-READY NPPN_BUFFERACTIVATED ran with no
                // settings loaded, took featureActiveForActiveBufferPublic()
                // for false and DISABLED highlighting via the else branch
                // (g_enabled=false). Re-enable here, then restyle — without
                // this the editor-window highlighting never applied on
                // startup.
                mn::highlight::setHighlightEnabled(true);
                mn::highlight::restyleDocument();
            } else {
                // MDN: the active buffer at startup is not markdown (e.g.
                // a .txt opened from the command line) — show the
                // placeholder instead of a stale/empty panel.
                mn::render::contentPipelinePushPlaceholder(
                    mn::npp::isMarkdownBuffer()
                        ? "Preview disabled for this file"
                        : "Not a Markdown file");
            }
            // MDN: user report — "editing mode does not turn on
            // automatically when opening a .md file". Notepad++ restores
            // the docked panel visibility itself (config.xml PluginDlg
            // isVisible="yes") AFTER NPPN_READY, so the adopt attempt below
            // usually finds IsWindowVisible still false; the re-check on
            // NPPN_BUFFERACTIVATED catches it. Keep the READY check for the
            // (rare) host that shows the panel before READY.
            if (mn::render::panelRestoredByHost()) {
                mn::render::adoptRestoredPanel();
            }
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
            // MDN: N++ restores the docked panel (config.xml PluginDlg
            // isVisible="yes") AFTER NPPN_READY — at READY time
            // IsWindowVisible(g_panel) is still false, so the adopt attempt
            // there fails. Re-check on every buffer activation: the first
            // one after startup finds the panel shown by the host and adopts
            // it (syncs g_visible + the menu check; the toggle
            // state lied on startup).
            if (mn::render::panelRestoredByHost()) {
                mn::render::adoptRestoredPanel();
                mn::npp::nppSend(
                    NPPM_SETMENUITEMCHECK,
                    mn::main::funcItems()[mn::main::togglePreviewFuncIndex()]._cmdID,
                    TRUE);
            }
            // MDN: new document in focus — push it instantly. The per-file
            // switch gates both the preview feed and the
            // highlighting; non-markdown files get a placeholder so the
            // panel does not keep showing the previous file (user report:
            // switching/closing tabs left the stale preview in place).
            if (mn::main::featureActiveForActiveBufferPublic()) {
                mn::render::contentPipelinePushDocument(true);
                // M5 (ADR-0002): style the markdown source in the editor.
                mn::highlight::restyleDocument();
            } else {
                mn::highlight::setHighlightEnabled(false);
                mn::render::contentPipelinePushPlaceholder(
                    mn::npp::isMarkdownBuffer()
                        ? "Preview disabled for this file"
                        : "Not a Markdown file");
            }
            mn::main::updateMenuChecksPublic();
            break;
        case NPPN_WORDSTYLESUPDATED:
            mn::highlight::refreshPalette();
            break;
        case NPPN_LANGCHANGED:
            if (mn::main::featureActiveForActiveBufferPublic()) {
                mn::highlight::restyleDocument();
            }
            mn::main::updateMenuChecksPublic();
            break;
        case NPPN_GLOBALMODIFIED:
            // MDN: Replace All in N++ ≥ 8.6.5 doesn't produce SCN_MODIFIED
            // for plugins — NPPN_GLOBALMODIFIED covers it.
            if (mn::main::featureActiveForActiveBufferPublic()) {
                mn::render::contentPipelineOnEditorChanged();
            }
            break;
        case SCN_MODIFIED:
            // MDN: editor content changed (SCN_MODIFIED arrives after
            // NPPM_ADDSCNMODIFIEDFLAGS registration).
            if ((notify->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) != 0 &&
                mn::main::featureActiveForActiveBufferPublic()) {
                mn::render::contentPipelineOnEditorChanged();
                // M5: restyle after each edit — cheap single-pass scanner
                // (docs ≤ the 2 MB render limit; the preview debounce gives
                // the same cadence as StackEdit's typing feedback).
                mn::highlight::restyleDocument();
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
