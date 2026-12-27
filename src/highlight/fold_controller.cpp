// MarkdownNative — heading-based code folding (backlog P1.2, rev.4 of ADR-0002).
//
// Scintilla side of heading folding: the per-line levels are pure logic in
// markdown/heading_folding.cpp (computeFoldLevels); this file only applies
// them to a control, shows the host's fold margin and enables Scintilla's
// built-in click-to-fold (SC_AUTOMATICFOLD_CLICK). No SCN_MARGINCLICK handler
// is needed: Editor::NotifyMarginClick() (Scintilla) handles the click itself
// when the margin is sensitive, carries SC_MASK_FOLDERS and
// SC_AUTOMATICFOLD_CLICK is set.
//
// Host integration notes (verified in Notepad++ sources):
//  * N++ owns the fold margin (index 3: _SC_MARGE_FOLDER): its init() sets
//    mask SC_MASK_FOLDERS and sensitivity, and its theme code defines markers
//    25..31 (setMakerStyle / performGlobalStyles). We therefore never redefine
//    SC_MARKNUM_FOLDER*; we only show the margin for markdown buffers (N++
//    hides it for L_TEXT via defineDocType) and OR in SC_AUTOMATICFOLD_CLICK.
//  * N++ sets SC_AUTOMATICFOLD_SHOW | SC_AUTOMATICFOLD_CHANGE once at startup
//    and never changes it, so the original value is restored on release.
//  * The fold margin width is per-language (N++ defineDocType/showMargin:
//    14 px at 96 DPI for languages that need folding, 0 for L_TEXT). Width is
//    restored only when the control still shows OUR document: after a buffer
//    switch N++ has already configured the margin for the new language and the
//    new document's own (e.g. C++) fold levels must be left alone.
// NOMINMAX: windows.h defines min/max macros that break std::min below.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "highlight/fold_controller.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Scintilla.h"
#include "markdown/heading_folding.h"
#include "utils/log.h"

namespace mn::highlight {
namespace {

// The next two constants must stay in sync with the mirrors in
// markdown/heading_folding.h (static_assert'ed below against Scintilla.h).
constexpr int kFoldMargin = 3; // N++ _SC_MARGE_FOLDER = 3

static_assert(mn::markdown::kFoldLevelBase == SC_FOLDLEVELBASE,
              "kFoldLevelBase must mirror SC_FOLDLEVELBASE");
static_assert(mn::markdown::kFoldLevelHeaderFlag == SC_FOLDLEVELHEADERFLAG,
              "kFoldLevelHeaderFlag must mirror SC_FOLDLEVELHEADERFLAG");

// Dynamic GetDpiForWindow resolution: the plugin keeps no Win10-only static
// import, the same way N++'s DPIManagerV2 loads it from user32.dll.
using FnGetDpiForWindow = UINT(WINAPI*)(HWND);
FnGetDpiForWindow g_getDpiForWindow = nullptr;
bool g_dpiResolved = false;

void resolveDpiApi() {
    if (g_dpiResolved) {
        return;
    }
    g_dpiResolved = true;
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        g_getDpiForWindow =
            reinterpret_cast<FnGetDpiForWindow>(reinterpret_cast<void*>(
                GetProcAddress(user32, "GetDpiForWindow")));
    }
}

// Same scaling as N++ ScintillaEditView::showMargin(_SC_MARGE_FOLDER):
// DPIManagerV2::scale(14, dpi) at 96 DPI baseline.
int foldMarginWidth(HWND sci) {
    resolveDpiApi();
    UINT dpi = 0;
    if (g_getDpiForWindow != nullptr && sci != nullptr) {
        dpi = g_getDpiForWindow(sci);
    }
    if (dpi == 0) {
        const HDC dc = GetDC(nullptr);
        if (dc != nullptr) {
            dpi = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
            ReleaseDC(nullptr, dc);
        }
    }
    if (dpi == 0) {
        dpi = USER_DEFAULT_SCREEN_DPI;
    }
    return MulDiv(14, static_cast<int>(dpi), USER_DEFAULT_SCREEN_DPI);
}

// Direct-function access to one Scintilla control: per-line fold messages are
// issued through the SCI_GETDIRECTFUNCTION/SCI_GETDIRECTPOINTER pair instead of
// SendMessage (no marshalling per line; a 2 MB document is ~20-50K lines).
struct DirectScintilla {
    SciFnDirect fn = nullptr;
    sptr_t ptr = 0;

    explicit DirectScintilla(HWND sci) {
        fn = reinterpret_cast<SciFnDirect>(static_cast<intptr_t>(
            SendMessage(sci, SCI_GETDIRECTFUNCTION, 0, 0)));
        ptr = static_cast<sptr_t>(SendMessage(sci, SCI_GETDIRECTPOINTER, 0, 0));
        if (fn == nullptr) {
            ptr = 0;
        }
    }

    sptr_t get(unsigned int message, uptr_t wParam = 0, sptr_t lParam = 0) const {
        return fn != nullptr ? fn(ptr, message, wParam, lParam) : 0;
    }

    void set(unsigned int message, uptr_t wParam = 0, sptr_t lParam = 0) const {
        if (fn != nullptr) {
            (void)fn(ptr, message, wParam, lParam);
        }
    }
};

// State of the folding configuration we installed on g_sci. Cleared by
// releaseHeadingFolding().
HWND g_sci = nullptr;       // control we configured (nullptr = folding off)
void* g_doc = nullptr;      // document the levels belong to (SCI_GETDOCPOINTER)
int g_savedWidth = -1;      // fold margin width before we showed it
int g_savedAutofold = -1;   // SC_AUTOMATICFOLD_* flags before we enabled CLICK
// Documents that currently carry heading fold levels we applied
// (SCI_GETDOCPOINTER). A document is remembered across buffer switches:
// N++ saves a buffer's collapsed-fold state when it is left and restores it
// from the fold levels when the buffer is activated again, so the levels are
// kept while folding is enabled and only cleared when folding is turned off
// for that document. Without the list, disabling folding on buffer B and then
// switching back to a markdown buffer A that was folded earlier would leave
// A's levels behind and N++ would hide A's collapsed lines with no fold
// margin to expand them again.
std::vector<void*> g_touchedDocs;

bool isTouchedDoc(const void* doc) {
    return std::find(g_touchedDocs.begin(), g_touchedDocs.end(), doc) !=
           g_touchedDocs.end();
}

void rememberTouchedDoc(void* doc) {
    if (doc != nullptr && !isTouchedDoc(doc)) {
        g_touchedDocs.push_back(doc);
    }
}

void forgetTouchedDoc(const void* doc) {
    g_touchedDocs.erase(
        std::remove(g_touchedDocs.begin(), g_touchedDocs.end(), doc),
        g_touchedDocs.end());
}

// Resets every fold level to Base and expands all folds (used when heading
// folding is disabled for a document).
void clearAllLevels(const DirectScintilla& direct) {
    const int lineCount = static_cast<int>(direct.get(SCI_GETLINECOUNT, 0, 0));
    for (int line = 0; line < lineCount; ++line) {
        if (direct.get(SCI_GETFOLDLEVEL, static_cast<uptr_t>(line), 0) !=
            SC_FOLDLEVELBASE) {
            direct.set(SCI_SETFOLDLEVEL, static_cast<uptr_t>(line),
                       SC_FOLDLEVELBASE);
        }
    }
    direct.set(SCI_FOLDALL, static_cast<uptr_t>(SC_FOLDACTION_EXPAND), 0);
}

// Applies the heading levels to the current document. Unchanged lines are not
// rewritten: a user-collapsed fold is stored in Scintilla's per-line state and
// is preserved when the same level is re-sent, while the read-compare protects
// against stale levels after N++ restyled or wiped the document
// (SCI_CLEARDOCUMENTSTYLE / restyleBuffer resets all levels to Base).
void applyLevels(const DirectScintilla& direct, std::string_view text) {
    const std::vector<int> levels = mn::markdown::computeFoldLevels(text);
    const int lineCount = static_cast<int>(direct.get(SCI_GETLINECOUNT, 0, 0));
    const int count =
        std::min(lineCount, static_cast<int>(levels.size()));
    if (lineCount != static_cast<int>(levels.size())) {
        utils::Log::warn("folding: line count mismatch (scintilla=" +
                         std::to_string(lineCount) +
                         ", text=" + std::to_string(levels.size()) + ")");
    }
    for (int line = 0; line < count; ++line) {
        const sptr_t want = static_cast<sptr_t>(levels[static_cast<size_t>(line)]);
        if (direct.get(SCI_GETFOLDLEVEL, static_cast<uptr_t>(line), 0) != want) {
            direct.set(SCI_SETFOLDLEVEL, static_cast<uptr_t>(line), want);
        }
    }
}

} // namespace

void applyHeadingFolding(HWND sci, std::string_view text, bool enabled) {
    if (sci == nullptr || !IsWindow(sci)) {
        return;
    }
    const void* doc = reinterpret_cast<const void*>(static_cast<intptr_t>(
        SendMessage(sci, SCI_GETDOCPOINTER, 0, 0)));
    // Old control, or the same control after a buffer switch: drop the
    // configuration we installed for the previous document. Its fold levels
    // stay in the document (they are remembered in g_touchedDocs and cleared
    // when folding is turned off); only the margin/autofold state goes back.
    if (g_sci != nullptr && (g_sci != sci || g_doc != doc)) {
        releaseHeadingFolding(g_sci);
    }
    if (!enabled) {
        if (g_sci == sci) {
            // Folding switched off on the document we just configured: reset
            // its levels, hide the margin and restore the host autofold flags.
            releaseHeadingFolding(sci);
        } else if (isTouchedDoc(doc)) {
            // Folding is off for a document that still carries heading levels
            // from an earlier session (the setting was toggled while another
            // buffer was active): clear them so N++ cannot restore stale
            // collapsed lines without a fold margin to expand them.
            clearAllLevels(DirectScintilla(sci));
            forgetTouchedDoc(doc);
        }
        return;
    }

    if (g_sci == nullptr) {
        g_savedWidth = static_cast<int>(
            SendMessage(sci, SCI_GETMARGINWIDTHN, static_cast<WPARAM>(kFoldMargin), 0));
        g_savedAutofold = static_cast<int>(
            SendMessage(sci, SCI_GETAUTOMATICFOLD, 0, 0));
        g_sci = sci;
        g_doc = const_cast<void*>(doc);
    }

    const DirectScintilla direct(sci);
    // N++ already sets the mask/sensitivity in ScintillaEditView::init(); set
    // them defensively (same values, harmless) and enable built-in clicks. All
    // three setters call InvalidateStyleRedraw() unconditionally in Scintilla,
    // so read-compare first: a restyle runs on every edit, and this keeps the
    // common case free of extra full-margin/editor invalidations.
    if (direct.get(SCI_GETMARGINMASKN, static_cast<uptr_t>(kFoldMargin), 0) !=
        SC_MASK_FOLDERS) {
        direct.set(SCI_SETMARGINMASKN, static_cast<uptr_t>(kFoldMargin),
                   static_cast<sptr_t>(SC_MASK_FOLDERS));
    }
    if (direct.get(SCI_GETMARGINSENSITIVEN, static_cast<uptr_t>(kFoldMargin), 0) == 0) {
        direct.set(SCI_SETMARGINSENSITIVEN, static_cast<uptr_t>(kFoldMargin), 1);
    }
    const int autoFold = (g_savedAutofold < 0 ? 0 : g_savedAutofold) |
                         SC_AUTOMATICFOLD_CLICK;
    if (direct.get(SCI_GETAUTOMATICFOLD, 0, 0) != autoFold) {
        direct.set(SCI_SETAUTOMATICFOLD, static_cast<uptr_t>(autoFold), 0);
    }
    // N++ hides the fold margin for L_TEXT (markdown) buffers; show it only
    // while folding is enabled. Do not overwrite a width N++ already set.
    if (direct.get(SCI_GETMARGINWIDTHN, static_cast<uptr_t>(kFoldMargin), 0) == 0) {
        direct.set(SCI_SETMARGINWIDTHN, static_cast<uptr_t>(kFoldMargin),
                   static_cast<sptr_t>(foldMarginWidth(sci)));
    }

    rememberTouchedDoc(const_cast<void*>(doc));
    applyLevels(direct, text);
}

void releaseHeadingFolding(HWND sci) {
    if (g_sci == nullptr || sci != g_sci) {
        return;
    }
    if (IsWindow(g_sci)) {
        const DirectScintilla direct(g_sci);
        const void* currentDoc = reinterpret_cast<const void*>(static_cast<intptr_t>(
            direct.get(SCI_GETDOCPOINTER, 0, 0)));
        // Reset a document we folded to Base only when the control still shows
        // it (buffer switch: the previous document keeps its levels until it is
        // folded again or folding is switched off on it); hide the margin again.
        if (currentDoc != nullptr && currentDoc == g_doc) {
            clearAllLevels(direct);
            forgetTouchedDoc(currentDoc);
            if (g_savedWidth >= 0) {
                direct.set(SCI_SETMARGINWIDTHN, static_cast<uptr_t>(kFoldMargin),
                           static_cast<sptr_t>(g_savedWidth));
            }
        }
        // The autofold flags are control-global and N++ never changes them:
        // restore the original value so the host's own margin-click handling
        // (non-markdown languages) is exactly as before.
        if (g_savedAutofold >= 0) {
            direct.set(SCI_SETAUTOMATICFOLD, static_cast<uptr_t>(g_savedAutofold), 0);
        }
    }
    g_sci = nullptr;
    g_doc = nullptr;
    g_savedWidth = -1;
    g_savedAutofold = -1;
}

} // namespace mn::highlight
