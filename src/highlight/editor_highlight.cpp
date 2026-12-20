// MarkdownNative — editor highlighting implementation (M5, ADR-0002).
#include "highlight/editor_highlight.h"

#include <windows.h>

#include <cstring>
#include <string>

#include "Scintilla.h"
#include "highlight/markdown_styler.h"
#include "npp/npp_plugin_api.h"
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
    npp::sciSend(SCI_GETLEXERLANGUAGE, 0, reinterpret_cast<LPARAM>(lang));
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
    };
}

void applyPalette() {
    const Palette p = currentPalette();

    auto setFore = [](int style, COLORREF c) {
        npp::sciSend(SCI_STYLESETFORE, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(c));
    };
    auto setBack = [](int style, COLORREF c) {
        npp::sciSend(SCI_STYLESETBACK, static_cast<WPARAM>(style),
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
    npp::sciSend(SCI_STYLESETBOLD, kStyleHeading, TRUE);
    npp::sciSend(SCI_STYLESETSIZE, kStyleHeading, kBaseFontSize + 3);

    setFore(kStyleMarker, p.marker);
    npp::sciSend(SCI_STYLESETBOLD, kStyleMarker, FALSE);
    npp::sciSend(SCI_STYLESETSIZE, kStyleMarker, kBaseFontSize);

    setFore(kStyleEmphasis, p.emphasis);
    npp::sciSend(SCI_STYLESETITALIC, kStyleEmphasis, TRUE);
    npp::sciSend(SCI_STYLESETSIZE, kStyleEmphasis, kBaseFontSize);

    setFore(kStyleStrong, p.strong);
    npp::sciSend(SCI_STYLESETBOLD, kStyleStrong, TRUE);
    npp::sciSend(SCI_STYLESETSIZE, kStyleStrong, kBaseFontSize);

    setFore(kStyleCode, p.code);
    setBack(kStyleCode, p.codeBack);
    npp::sciSend(SCI_STYLESETFONT, kStyleCode,
                 reinterpret_cast<LPARAM>("Consolas"));
    npp::sciSend(SCI_STYLESETSIZE, kStyleCode, kBaseFontSize);

    setFore(kStyleQuote, p.quote);
    npp::sciSend(SCI_STYLESETITALIC, kStyleQuote, TRUE);
    npp::sciSend(SCI_STYLESETSIZE, kStyleQuote, kBaseFontSize);

    setFore(kStyleLink, p.link);
    npp::sciSend(SCI_STYLESETUNDERLINE, kStyleLink, TRUE);
    npp::sciSend(SCI_STYLESETSIZE, kStyleLink, kBaseFontSize);
}

} // namespace

// MDN: copy STYLE_DEFAULT attributes onto every slot we own. Used when we
// stop styling a buffer: our heading slot carried a larger font (taller line
// metrics) and the code slot a different font face; both must go back to the
// N++ default before the control is returned, or the line spacing stays
// inflated until N++ rebuilds its style table on the next buffer activation.
void resetOwnedSlotsToDefault() {
    // Read every relevant attribute of STYLE_DEFAULT and mirror it.
    const int defSize = static_cast<int>(
        npp::sciSend(SCI_STYLEGETSIZE, STYLE_DEFAULT, 0));
    char defFont[128]{};
    npp::sciSend(SCI_STYLEGETFONT, STYLE_DEFAULT,
                 reinterpret_cast<LPARAM>(defFont));
    const COLORREF defFore = static_cast<COLORREF>(
        npp::sciSend(SCI_STYLEGETFORE, STYLE_DEFAULT, 0));
    const COLORREF defBack = static_cast<COLORREF>(
        npp::sciSend(SCI_STYLEGETBACK, STYLE_DEFAULT, 0));

    const int slots[] = {kStyleHeading, kStyleMarker,  kStyleEmphasis,
                         kStyleStrong,  kStyleCode,    kStyleQuote,
                         kStyleLink};
    for (const int slot : slots) {
        npp::sciSend(SCI_STYLESETSIZE, static_cast<WPARAM>(slot), defSize);
        npp::sciSend(SCI_STYLESETFONT, static_cast<WPARAM>(slot),
                     reinterpret_cast<LPARAM>(defFont));
        npp::sciSend(SCI_STYLESETBOLD, static_cast<WPARAM>(slot), FALSE);
        npp::sciSend(SCI_STYLESETITALIC, static_cast<WPARAM>(slot), FALSE);
        npp::sciSend(SCI_STYLESETUNDERLINE, static_cast<WPARAM>(slot), FALSE);
        npp::sciSend(SCI_STYLESETFORE, static_cast<WPARAM>(slot), defFore);
        npp::sciSend(SCI_STYLESETBACK, static_cast<WPARAM>(slot), defBack);
    }
}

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
    if (!g_enabled && g_active) {
        // Restore the buffer's own lexer by recreating it via NPPM_CREATELEXER
        // (a captured ILexer5* is not retrievable in Scintilla 5). MDN: the
        // replacement must be a FRESH object — Scintilla 5 owns and Release()es
        // the lexer SETILEXER receives, and our own null lexer from the enable
        // step is destroyed by this very call.
        if (g_savedLexerName[0] != '\0') {
            std::wstring wide(mn::utils::utf8ToWide(g_savedLexerName));
            void* lex = reinterpret_cast<void*>(
                npp::nppSend(NPPM_CREATELEXER, 0,
                             reinterpret_cast<LPARAM>(wide.c_str())));
            if (lex != nullptr) {
                npp::sciSend(SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(lex));
            }
            g_savedLexerName[0] = '\0';
        }
        // MDN: user report — after toggling highlighting off the line spacing
        // stayed larger than the N++ default until a tab switch. Root cause:
        // the heading style slot (1) kept its enlarged font (kBaseFontSize+3)
        // and its font name; SCI_CLEARDOCUMENTSTYLE resets style BYTES but not
        // style DEFINITIONS. Scintilla computes the line height from the tallest
        // style DEFINITION, so the enlarged heading slot kept inflating every
        // line even with no bytes styled by it. N++ rebuilds its own style
        // table only on buffer activation — hence the tab-switch workaround.
        // Fix: before returning the control, copy STYLE_DEFAULT's attributes
        // (size, font name, bold/italic/underline off, default fore/back) onto
        // every slot we own — restores the exact N++ default line metrics.
        resetOwnedSlotsToDefault();
        npp::sciSend(SCI_CLEARDOCUMENTSTYLE);
        g_active = false;
        g_styledSci = nullptr;
    } else if (g_enabled && !g_active) {
        restyleDocument();
    }
}

void restyleDocument() {
    if (!g_enabled) {
        return;
    }
    try {
        // MDN: N++ may have reassigned the lexer behind our back (buffer
        // switch, LANGCHANGED). When the active Scintilla changed or our
        // lexer was replaced, re-adopt the control.
        if (g_active) {
            if (npp::activeScintilla() != g_styledSci ||
                !ourLexerInstalled()) {
                g_active = false;
                g_styledSci = nullptr;
                g_savedLexerName[0] = '\0';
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
            npp::sciSend(SCI_GETLEXERLANGUAGE, 0, reinterpret_cast<LPARAM>(cur));
            strcpy_s(g_savedLexerName, cur);
            npp::sciSend(SCI_SETILEXER, 0,
                         reinterpret_cast<LPARAM>(nullLexer));
            g_styledSci = npp::activeScintilla();
            g_active = true;
        }
        applyPalette();

        const LRESULT len = npp::sciSend(SCI_GETLENGTH);
        if (len <= 0) {
            return;
        }
        std::string buf(static_cast<size_t>(len) + 1, '\0');
        npp::sciSend(SCI_GETTEXT, static_cast<WPARAM>(buf.size()),
                     reinterpret_cast<LPARAM>(buf.data()));
        buf.resize(strlen(buf.c_str()));

        const std::vector<StyleRun> runs = styleMarkdown(buf);

        // MDN: mask 31 (0x1F) = apply all 5 low bits of the style byte —
        // with mask 0 SCI_SETSTYLING is a no-op (ScintillaDoc/ScintillaUsage:
        // SciTE sends SCI_STARTSTYLING(start, 31) before SETSTYLING runs;
        // the mask selects WHICH style bits SETSTYLING may change).
        npp::sciSend(SCI_STARTSTYLING, 0, 31);
        int pos = 0;
        for (const StyleRun& r : runs) {
            if (r.start > pos) {
                npp::sciSend(SCI_SETSTYLING, static_cast<WPARAM>(r.start - pos), 0);
            }
            npp::sciSend(SCI_SETSTYLING, static_cast<WPARAM>(r.length),
                         static_cast<LPARAM>(r.style));
            pos = r.start + r.length;
        }
        if (pos < static_cast<int>(buf.size())) {
            npp::sciSend(SCI_SETSTYLING,
                         static_cast<WPARAM>(buf.size() - pos), 0);
        }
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
