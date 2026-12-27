// MarkdownNative — editor highlighting implementation (M5, ADR-0002).
#include "highlight/editor_highlight.h"

#include <windows.h>

#include <cstring>
#include <string>
#include <string_view>

#include "Scintilla.h"
#include "highlight/fold_controller.h"
#include "highlight/markdown_styler.h"
#include "npp/npp_plugin_api.h"
#include "settings/settings_store.h"
#include "utils/log.h"
#include "utils/str.h"

namespace mn::highlight {
namespace {

// MDN: Scintilla 5 SCI_SETILEXER takes an ILexer5* pointer, NOT a numeric
// SCLEX_* id (SCLEX_CONTAINER does not exist in Scintilla 5 at all — the
// ADR-0002 v1 wording was wrong). The plugin-style equivalent of the old
// container mode: install a real lexer that produces no styling of its own.
// NPPM_CREATELEXER returns a Lexilla ILexer5* we may pass to SCI_SETILEXER.
// A "null" lexer name yields the plain-text lexer: no lexical styling, so our
// SCI_SETSTYLING bytes stick until the next restyle.
//
// CAUTION: NPPM_CREATELEXER is only documented in the vendored headers from
// N++ 8.7.x (Notepad_plus_msgs.h:898). The message returns nullptr on older
// N++ — then highlighting is skipped (editor keeps its own lexer).

// MDN: previous lexer NAME (narrow, as Scintilla reports it) to restore when
// we stop styling a buffer; the wide copy for NPPM_CREATELEXER is made on
// use (SCI_GETLEXER returns an opaque int id in Scintilla 5, not a pointer —
// restorable path is NPPM_CREATELEXER by name).
char g_savedLexerName[64]{};

constexpr int kBaseFontSize = 11; // pt; heading sizes are relative to this

// MDN: strikethrough is not a style attribute in the vendored Scintilla.h
// (SCI_STYLESETSTRIKE is absent), so ~~text~~ is painted with the built-in
// INDIC_STRIKE indicator on the kStyleStrikethrough runs (ADR-0002 rev.3).
// The indicator number is allocated from N++ so it cannot collide with the
// host or other plugins; -1 means allocation failed (slot colour still works).
int g_strikeIndicator = -1;
bool g_strikeIndicatorWarned = false;

bool g_enabled = true;   // feature on/off (settings later)
bool g_active = false;   // current buffer actually styled by us
HWND g_styledSci = nullptr; // Scintilla we installed our lexer on

// MDN: N++ reassigns the buffer lexer when switching buffers (and on
// LANGCHANGED); after md → non-md → md the control no longer holds our
// lexer even though g_active says it does. Track the styled control and
// compare SCI_GETLEXERLANGUAGE ("null" = our plain lexer). Never call
// SCI_GETLEXER: in Scintilla 5 its result is a COM-style object id, not a
// pointer safe to touch (calling methods through it crashed N++ 0xC0000005).
bool ourLexerInstalled() {
    if (!g_active || g_styledSci == nullptr) {
        return false;
    }
    // MDN: Scintilla reports the lexer language as a narrow (ANSI/UTF-8)
    // string — a wchar_t buffer here reads garbage.
    char lang[32]{};
    SendMessage(g_styledSci, SCI_GETLEXERLANGUAGE, 0, reinterpret_cast<LPARAM>(lang));
    return strcmp(lang, "null") == 0;
}

// MDN: create a FRESH null lexer for every install. Scintilla 5 owns and
// Release()es whatever SCI_SETILEXER received, so a cached ILexer5*
// becomes a dangling pointer the moment the next SETILEXER replaces it —
// re-installing that stale pointer corrupted the heap and crashed N++
// (0xc0000374) on the 3rd Ctrl+Alt+M toggle (off → on → off). Never cache
// the result across installs (the old g_nullLexer cache did exactly that).
void* createNullLexer() {
    // NPPM_CREATELEXER(0, const wchar_t* name) -> void* ILexer5 (N++ ≥ 8.7).
    void* lexer = reinterpret_cast<void*>(
        npp::nppSend(NPPM_CREATELEXER, 0,
                     reinterpret_cast<LPARAM>(L"null")));
    if (lexer == nullptr) {
        utils::Log::error(
            "highlight: NPPM_CREATELEXER returned null — highlighting disabled");
    }
    return lexer;
}

// MDN: palette from the N++ default editor colors + StackEdit look.
// Light values follow markdownHighlighting.scss; dark ones are the N++
// dark theme approximations.
struct Palette {
    COLORREF heading;
    COLORREF marker;
    COLORREF emphasis;
    COLORREF strong;
    COLORREF code;
    COLORREF quote;
    COLORREF link;
    COLORREF codeBack;
    COLORREF fenceInfo;
};

Palette currentPalette() {
    const BOOL dark = static_cast<BOOL>(
        npp::nppSend(NPPM_ISDARKMODEENABLED, 0, 0));
    if (dark) {
        return Palette{
            RGB(0xDC, 0xDC, 0xAA), // heading — warm yellow (StackEdit dark)
            RGB(0x76, 0x76, 0x76), // marker — grey
            RGB(0xC8, 0xC8, 0xC8), // emphasis — italic light grey
            RGB(0xF0, 0xF0, 0xF0), // strong — near white
            RGB(0xB5, 0xD8, 0xF0), // code — light blue
            RGB(0x9A, 0x9A, 0x9A), // quote — grey
            RGB(0x6F, 0xB3, 0xE2), // link — blue
            RGB(0x2A, 0x2A, 0x2A), // code background
            RGB(0x9A, 0x9A, 0x9A), // fence info string — grey
        };
    }
    return Palette{
        RGB(0x33, 0x33, 0x33), // heading — StackEdit #333
        RGB(0xAA, 0xAA, 0xAA), // marker — grey (StackEdit muted)
        RGB(0x55, 0x55, 0x55), // emphasis
        RGB(0x00, 0x00, 0x00), // strong — black
        RGB(0x99, 0x3, 0x33),  // code — dark red (StackEdit code token)
        RGB(0x76, 0x76, 0x6E), // quote — grey
        RGB(0x1E, 0x6F, 0xB7), // link — blue
        RGB(0xF0, 0xF0, 0xF0), // code background
        RGB(0x7A, 0x7A, 0x7A), // fence info string — grey
    };
}

// MDN: lazily allocate one indicator id for our strikethrough painting.
// NPPM_ALLOCATEINDICATOR (Notepad_plus_msgs.h:950) reserves the id so it does
// not clash with N++ or another plugin; callers treat -1 as "no indicator".
int strikeIndicator() {
    if (g_strikeIndicator >= 0) {
        return g_strikeIndicator;
    }
    if (npp::g_nppData._nppHandle == nullptr) {
        return -1;
    }
    int id = -1;
    const LRESULT ok = npp::nppSend(NPPM_ALLOCATEINDICATOR, 1,
                                    reinterpret_cast<LPARAM>(&id));
    if (ok == TRUE && id >= 0) {
        g_strikeIndicator = id;
    } else if (!g_strikeIndicatorWarned) {
        g_strikeIndicatorWarned = true;
        utils::Log::error(
            "highlight: NPPM_ALLOCATEINDICATOR failed — strikethrough indicator disabled");
    }
    return g_strikeIndicator;
}

// MDN: drop every indicator range of our indicator on a control (used before
// re-filling and when highlighting is released so struck text does not stick).
void clearStrikeIndicator(HWND sci) {
    if (sci == nullptr || !IsWindow(sci) || g_strikeIndicator < 0) {
        return;
    }
    const LRESULT len = SendMessage(sci, SCI_GETLENGTH, 0, 0);
    if (len <= 0) {
        return;
    }
    SendMessage(sci, SCI_SETINDICATORCURRENT,
                static_cast<WPARAM>(g_strikeIndicator), 0);
    SendMessage(sci, SCI_INDICATORCLEARRANGE, 0, static_cast<LPARAM>(len));
}

void applyPalette() {
    const Palette p = currentPalette();
    const HWND sci = npp::activeScintilla();
    const COLORREF editorBack = static_cast<COLORREF>(
        npp::nppSend(NPPM_GETEDITORDEFAULTBACKGROUNDCOLOR, 0, 0));

    auto setFore = [sci](int style, COLORREF c) {
        SendMessage(sci, SCI_STYLESETFORE, static_cast<WPARAM>(style),
                    static_cast<LPARAM>(c));
    };
    auto setBack = [sci](int style, COLORREF c) {
        SendMessage(sci, SCI_STYLESETBACK, static_cast<WPARAM>(style),
                    static_cast<LPARAM>(c));
    };

    // Slot 0 mirrors the default text (font/size from STYLE_DEFAULT).
    setFore(kStyleDefault, static_cast<COLORREF>(
        npp::nppSend(NPPM_GETEDITORDEFAULTFOREGROUNDCOLOR, 0, 0)));
    setBack(kStyleDefault, static_cast<COLORREF>(
        npp::nppSend(NPPM_GETEDITORDEFAULTBACKGROUNDCOLOR, 0, 0)));

    setFore(kStyleHeading, p.heading);
    setBack(kStyleHeading, static_cast<COLORREF>(
        npp::nppSend(NPPM_GETEDITORDEFAULTBACKGROUNDCOLOR, 0, 0)));
    SendMessage(sci, SCI_STYLESETBOLD, kStyleHeading, TRUE);
    SendMessage(sci, SCI_STYLESETSIZE, kStyleHeading, kBaseFontSize + 3);

    setFore(kStyleMarker, p.marker);
    SendMessage(sci, SCI_STYLESETBOLD, kStyleMarker, FALSE);
    SendMessage(sci, SCI_STYLESETSIZE, kStyleMarker, kBaseFontSize);

    setFore(kStyleEmphasis, p.emphasis);
    SendMessage(sci, SCI_STYLESETITALIC, kStyleEmphasis, TRUE);
    SendMessage(sci, SCI_STYLESETSIZE, kStyleEmphasis, kBaseFontSize);

    setFore(kStyleStrong, p.strong);
    SendMessage(sci, SCI_STYLESETBOLD, kStyleStrong, TRUE);
    SendMessage(sci, SCI_STYLESETSIZE, kStyleStrong, kBaseFontSize);

    setFore(kStyleCode, p.code);
    setBack(kStyleCode, p.codeBack);
    SendMessage(sci, SCI_STYLESETFONT, kStyleCode,
                reinterpret_cast<LPARAM>("Consolas"));
    SendMessage(sci, SCI_STYLESETSIZE, kStyleCode, kBaseFontSize);

    setFore(kStyleQuote, p.quote);
    SendMessage(sci, SCI_STYLESETITALIC, kStyleQuote, TRUE);
    SendMessage(sci, SCI_STYLESETSIZE, kStyleQuote, kBaseFontSize);

    setFore(kStyleLink, p.link);
    SendMessage(sci, SCI_STYLESETUNDERLINE, kStyleLink, TRUE);
    SendMessage(sci, SCI_STYLESETSIZE, kStyleLink, kBaseFontSize);

    // MDN: rev.3 slots. Strikethrough text takes the emphasis colour and is
    // crossed out with INDIC_STRIKE (filled per run in restyleDocument).
    setFore(kStyleStrikethrough, p.emphasis);
    setBack(kStyleStrikethrough, editorBack);
    SendMessage(sci, SCI_STYLESETBOLD, kStyleStrikethrough, FALSE);
    SendMessage(sci, SCI_STYLESETITALIC, kStyleStrikethrough, FALSE);
    SendMessage(sci, SCI_STYLESETSIZE, kStyleStrikethrough, kBaseFontSize);
    const int strikeInd = strikeIndicator();
    if (strikeInd >= 0) {
        SendMessage(sci, SCI_INDICSETSTYLE, static_cast<WPARAM>(strikeInd),
                    INDIC_STRIKE);
        SendMessage(sci, SCI_INDICSETFORE, static_cast<WPARAM>(strikeInd),
                    static_cast<LPARAM>(p.emphasis));
    }

    // Inline code: monospace + code colour, no background (unlike kStyleCode).
    setFore(kStyleCodeInline, p.code);
    setBack(kStyleCodeInline, editorBack);
    SendMessage(sci, SCI_STYLESETFONT, kStyleCodeInline,
                reinterpret_cast<LPARAM>("Consolas"));
    SendMessage(sci, SCI_STYLESETSIZE, kStyleCodeInline, kBaseFontSize);

    // Fence info-string (language name after the opening fence).
    setFore(kStyleFenceInfo, p.fenceInfo);
    setBack(kStyleFenceInfo, editorBack);
    SendMessage(sci, SCI_STYLESETSIZE, kStyleFenceInfo, kBaseFontSize);
}

// MDN: copy STYLE_DEFAULT attributes onto every slot we own on the given
// Scintilla control. Style DEFINITIONS belong to the control, not the buffer,
// so this must target the control we styled — not whichever one happens to be
// active when the user switches tabs.
void resetOwnedSlotsToDefault(HWND sci) {
    if (sci == nullptr || !IsWindow(sci)) {
        return;
    }
    const int defSize = static_cast<int>(
        SendMessage(sci, SCI_STYLEGETSIZE, STYLE_DEFAULT, 0));
    char defFont[128]{};
    SendMessage(sci, SCI_STYLEGETFONT, STYLE_DEFAULT,
                reinterpret_cast<LPARAM>(defFont));
    const COLORREF defFore = static_cast<COLORREF>(
        SendMessage(sci, SCI_STYLEGETFORE, STYLE_DEFAULT, 0));
    const COLORREF defBack = static_cast<COLORREF>(
        SendMessage(sci, SCI_STYLEGETBACK, STYLE_DEFAULT, 0));

    const int slots[] = {kStyleHeading,     kStyleMarker,        kStyleEmphasis,
                         kStyleStrong,      kStyleCode,          kStyleQuote,
                         kStyleLink,        kStyleStrikethrough, kStyleCodeInline,
                         kStyleFenceInfo};
    for (const int slot : slots) {
        SendMessage(sci, SCI_STYLESETSIZE, static_cast<WPARAM>(slot), defSize);
        SendMessage(sci, SCI_STYLESETFONT, static_cast<WPARAM>(slot),
                    reinterpret_cast<LPARAM>(defFont));
        SendMessage(sci, SCI_STYLESETBOLD, static_cast<WPARAM>(slot), FALSE);
        SendMessage(sci, SCI_STYLESETITALIC, static_cast<WPARAM>(slot), FALSE);
        SendMessage(sci, SCI_STYLESETUNDERLINE, static_cast<WPARAM>(slot), FALSE);
        SendMessage(sci, SCI_STYLESETFORE, static_cast<WPARAM>(slot), defFore);
        SendMessage(sci, SCI_STYLESETBACK, static_cast<WPARAM>(slot), defBack);
    }
}

// MDN: restore the control we took over: its original lexer (fresh object by
// name), the style definitions we grew, and the style bytes. Applied to the
// STYLED control itself so switching tabs cannot leave the old buffer with
// inflated line spacing or our null lexer.
void releaseStyledControl() {
    const HWND sci = g_styledSci;
    if (sci != nullptr && IsWindow(sci)) {
        // Backlog P1.2: drop heading folding before the document style/lexer
        // reset so the fold margin and the host's autofold flags go back.
        releaseHeadingFolding(sci);
        if (g_savedLexerName[0] != '\0') {
            const std::wstring wide(mn::utils::utf8ToWide(g_savedLexerName));
            void* lex = reinterpret_cast<void*>(
                npp::nppSend(NPPM_CREATELEXER, 0,
                             reinterpret_cast<LPARAM>(wide.c_str())));
            if (lex != nullptr) {
                SendMessage(sci, SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(lex));
            }
        }
        resetOwnedSlotsToDefault(sci);
        clearStrikeIndicator(sci);
        SendMessage(sci, SCI_CLEARDOCUMENTSTYLE, 0, 0);
    }
    g_savedLexerName[0] = '\0';
    g_active = false;
    g_styledSci = nullptr;
}

} // namespace

bool isHighlightActive() { return g_active; }

// MDN: no isMarkdownBuffer() gate in setHighlightEnabled/restyleDocument.
// The CALLER decides (plugin.cpp): markdown buffers get highlighting
// automatically; any other buffer gets it only via the Ctrl+Alt+M per-file
// override (a .txt holding markdown content must be highlightable too —
// user report: the native view mode could not be enabled on such files).

void setHighlightEnabled(bool enabled) {
    if (enabled == g_enabled) {
        return;
    }
    g_enabled = enabled;
    if (!g_enabled) {
        if (g_active) {
            releaseStyledControl();
        }
    } else if (!g_active) {
        restyleDocument();
    }
}

void restyleDocument() {
    if (!g_enabled) {
        return;
    }
    try {
        const HWND active = npp::activeScintilla();
        if (active == nullptr) {
            return;
        }
        // MDN: N++ may have reassigned the lexer behind our back (buffer
        // switch, LANGCHANGED). Releasing targets the control we styled, so
        // the previous buffer gets its style table back.
        if (g_active) {
            if (g_styledSci != active) {
                releaseStyledControl();
            } else if (!ourLexerInstalled()) {
                // Host replaced our lexer on the same control: reset only the
                // style definitions we grew; do not overwrite the host's lexer.
                // Heading folding state (margin/autofold) goes back as well.
                releaseHeadingFolding(active);
                resetOwnedSlotsToDefault(active);
                clearStrikeIndicator(active);
                SendMessage(active, SCI_CLEARDOCUMENTSTYLE, 0, 0);
                g_savedLexerName[0] = '\0';
                g_active = false;
                g_styledSci = nullptr;
            }
        }
        // MDN: install our plain lexer once per buffer; Scintilla stops
        // styling the document itself and our style bytes stick.
        if (!g_active) {
            void* nullLexer = createNullLexer();
            if (nullLexer == nullptr) {
                return; // older N++ — degrade to no highlighting
            }
            // MDN: remember the current lexer NAME (narrow, per Scintilla)
            // to restore later.
            char cur[64]{};
            SendMessage(active, SCI_GETLEXERLANGUAGE, 0, reinterpret_cast<LPARAM>(cur));
            cur[63] = '\0';
            strcpy_s(g_savedLexerName, cur);
            SendMessage(active, SCI_SETILEXER, 0,
                        reinterpret_cast<LPARAM>(nullLexer));
            g_styledSci = active;
            g_active = true;
        }
        applyPalette();

        const LRESULT len = SendMessage(active, SCI_GETLENGTH, 0, 0);
        if (len <= 0) {
            // Backlog P1.2: an empty document still has one fold line; keep the
            // controller in sync (and honor the setting on an empty buffer).
            applyHeadingFolding(active, std::string_view(),
                                settings::current().headingFoldingEnabled);
            return;
        }
        // MDN: audit fix — restyle is a WHOLE-document pass (full text copy +
        // style scan) running after EVERY SCN_MODIFIED keystroke. Above the
        // 2 MB render limit this stalls the UI thread on each keypress; the
        // preview already renders such documents on demand only, so match
        // that policy: style only the first 2 MB and stop restyling beyond it.
        constexpr LRESULT kMaxStyledBytes = 2 * 1024 * 1024;
        if (len > kMaxStyledBytes) {
            static bool warnedOnce = false;
            if (!warnedOnce) {
                warnedOnce = true;
                utils::Log::warn(
                    "restyleDocument: document exceeds 2 MB — styling "
                    "truncated to the first 2 MB (matches the preview "
                    "on-demand render policy)");
            }
            applyHeadingFolding(active, std::string_view(),
                                settings::current().headingFoldingEnabled);
            return;
        }
        // MDN: resize to the exact Scintilla length — strlen() truncated at an
        // embedded NUL byte and misaligned the style runs after it. The +1 is
        // the terminating NUL SCI_GETTEXT writes.
        std::string buf(static_cast<size_t>(len) + 1, '\0');
        SendMessage(active, SCI_GETTEXT, static_cast<WPARAM>(buf.size()),
                    reinterpret_cast<LPARAM>(buf.data()));
        buf.resize(static_cast<size_t>(len));

        const std::vector<StyleRun> runs = styleMarkdown(buf);

        // MDN: mask 31 (0x1F) = apply all 5 low bits of the style byte —
        // with mask 0 SCI_SETSTYLING is a no-op (ScintillaDoc/ScintillaUsage:
        // SciTE sends SCI_STARTSTYLING(start, 31) before SETSTYLING runs;
        // the mask selects WHICH style bits SETSTYLING may change).
        SendMessage(active, SCI_STARTSTYLING, 0, 31);
        int pos = 0;
        for (const StyleRun& r : runs) {
            if (r.start > pos) {
                SendMessage(active, SCI_SETSTYLING,
                            static_cast<WPARAM>(r.start - pos), 0);
            }
            SendMessage(active, SCI_SETSTYLING, static_cast<WPARAM>(r.length),
                        static_cast<LPARAM>(r.style));
            pos = r.start + r.length;
        }
        if (pos < static_cast<int>(buf.size())) {
            SendMessage(active, SCI_SETSTYLING,
                        static_cast<WPARAM>(buf.size() - pos), 0);
        }

        // MDN: strikethrough via INDIC_STRIKE. Clear the previous ranges first
        // (edits and style changes move/remove them), then fill one range per
        // kStyleStrikethrough run. Scintilla stores ranges in document bytes,
        // the same coordinates as the style runs.
        const int strikeInd = strikeIndicator();
        if (strikeInd >= 0) {
            SendMessage(active, SCI_SETINDICATORCURRENT,
                        static_cast<WPARAM>(strikeInd), 0);
            SendMessage(active, SCI_INDICATORCLEARRANGE, 0,
                        static_cast<LPARAM>(buf.size()));
            for (const StyleRun& r : runs) {
                if (r.style != kStyleStrikethrough) {
                    continue;
                }
                SendMessage(active, SCI_INDICATORFILLRANGE,
                            static_cast<WPARAM>(r.start),
                            static_cast<LPARAM>(r.length));
            }
        }

        // Backlog P1.2: heading-based folding, same pass as the restyle (the
        // text is already in `buf` — no second SCI_GETTEXT). The controller
        // shows the fold margin and applies the levels only for lines whose
        // level differs from Scintilla's current one.
        applyHeadingFolding(active, buf, settings::current().headingFoldingEnabled);
    } catch (...) {
        utils::Log::error("restyleDocument: exception swallowed");
    }
}

void refreshPalette() {
    if (!g_active) {
        return;
    }
    applyPalette();
    // SCI_STYLESET* changes require a restyle pass to reapply the runs.
    restyleDocument();
}

} // namespace mn::highlight
