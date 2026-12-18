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
#include "utils/log.h"
#include "utils/str.h"

namespace mn::main {
namespace {

constexpr int kFuncCount = 3;
FuncItem g_funcItems[kFuncCount]{};

constexpr int kTogglePreviewIndex = 0;

} // namespace

void fillFuncItems() {
    // [0] Toggle Preview — also the docked panel toggle (dlgID in DockedWidgetData).
    wcscpy_s(g_funcItems[0]._itemName, L"Toggle Preview");
    g_funcItems[0]._pFunc = cmdTogglePreview;

    // [1] separator
    g_funcItems[1]._pFunc = nullptr;

    // [2] About
    wcscpy_s(g_funcItems[2]._itemName, L"About");
    g_funcItems[2]._pFunc = cmdAbout;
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

void cmdAbout() {
    try {
        MessageBoxW(npp::g_nppData._nppHandle,
                    L"MarkdownNative 0.1.0 (M0 skeleton)\n"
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
            mn::render::createPanel();
            mn::render::contentPipelineStart();
            // MDN: subscribe to SCN_MODIFIED with insert/delete flags —
            // N++ forwards only a subset by default.
            mn::npp::nppSend(NPPM_ADDSCNMODIFIEDFLAGS, 0,
                             SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT);
            // MDN: the file opened from the command line activated BEFORE
            // NPPN_READY — push it now so the first paint is not missed.
            if (mn::npp::isMarkdownBuffer()) {
                mn::render::contentPipelinePushDocument(true);
            }
            mn::npp::nppSend(NPPM_SETMENUITEMCHECK,
                             mn::main::funcItems()[mn::main::togglePreviewFuncIndex()]._cmdID,
                             FALSE);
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
            // MDN: new document in focus — push it instantly.
            if (mn::npp::isMarkdownBuffer()) {
                mn::render::contentPipelinePushDocument(true);
            }
            // M5 (ADR-0002): style the markdown source in the editor.
            mn::highlight::restyleDocument();
            break;
        case NPPN_WORDSTYLESUPDATED:
            mn::highlight::refreshPalette();
            break;
        case NPPN_LANGCHANGED:
            mn::highlight::restyleDocument();
            break;
        case NPPN_GLOBALMODIFIED:
            // MDN: Replace All in N++ ≥ 8.6.5 doesn't produce SCN_MODIFIED
            // for plugins — NPPN_GLOBALMODIFIED covers it.
            if (mn::npp::isMarkdownBuffer()) {
                mn::render::contentPipelineOnEditorChanged();
            }
            break;
        case SCN_MODIFIED:
            // MDN: editor content changed (SCN_MODIFIED arrives after
            // NPPM_ADDSCNMODIFIEDFLAGS registration).
            if ((notify->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) != 0 &&
                mn::npp::isMarkdownBuffer()) {
                mn::render::contentPipelineOnEditorChanged();
                // M5: restyle after each edit — cheap single-pass scanner
                // (docs ≤ the 2 MB render limit; the preview debounce gives
                // the same cadence as StackEdit's typing feedback).
                mn::highlight::restyleDocument();
            }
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
