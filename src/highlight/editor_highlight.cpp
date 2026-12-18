// MarkdownNative — editor highlighting implementation (M5, ADR-0002).
#include "highlight/editor_highlight.h"

#include <windows.h>

#include <string>

#include "Scintilla.h"
#include "highlight/markdown_styler.h"
#include "npp/npp_plugin_api.h"
#include "utils/log.h"
#include "utils/str.h"

namespace mn::highlight {
namespace {

// MDN: SCLEX_CONTAINER is not in the vendored Scintilla.h (Notepad++ keeps
// its lexer set private). Fixed at the upstream Scintilla value 21 — see
// ADR-0002 for the provenance decision.
constexpr int kSclexContainer = 21;

// SCLEX_NULL (plain text) — same provenance note as kSclexContainer.
constexpr int kSclexNull = 3;

constexpr int kBaseFontSize = 11; // pt; heading sizes are relative to this

bool g_enabled = true;   // feature on/off (settings later)
bool g_active = false;   // current buffer actually styled by us
int g_savedLexer = -1;   // buffer lexer to restore on leave
HWND g_styledSci = nullptr; // Scintilla we installed the container lexer on

// MDN: N++ reassigns the buffer lexer when switching buffers (and on
// LANGCHANGED); after md → non-md → md the control no longer holds our
// container lexer even though g_active says it does. re-check the live lexer
// before each restyle and re-adopt the control when it was taken away.
bool containerLexerInstalled() {
    if (!g_active || g_styledSci == nullptr) {
        return false;
    }
    const LRESULT lexer = npp::sciSend(SCI_GETLEXER);
    return static_cast<int>(lexer) == kSclexContainer;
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

bool isHighlightActive() { return g_active; }

void setHighlightEnabled(bool enabled) {
    if (enabled == g_enabled) {
        return;
    }
    g_enabled = enabled;
    if (!g_enabled && g_active) {
        // Restore the buffer's own lexer.
        npp::sciSend(SCI_SETILEXER, 0, g_savedLexer);
        npp::sciSend(SCI_CLEARDOCUMENTSTYLE);
        g_active = false;
        g_styledSci = nullptr;
        g_savedLexer = -1;
    } else if (g_enabled && !g_active && npp::isMarkdownBuffer()) {
        restyleDocument();
    }
}

void restyleDocument() {
    if (!g_enabled || !npp::isMarkdownBuffer()) {
        return;
    }
    try {
        // MDN: N++ may have reassigned the lexer behind our back (buffer
        // switch, LANGCHANGED). When the active Scintilla changed or the
        // container lexer was replaced, re-adopt the control.
        if (g_active) {
            if (npp::activeScintilla() != g_styledSci ||
                !containerLexerInstalled()) {
                g_active = false;
                g_styledSci = nullptr;
                g_savedLexer = -1;
            }
        }
        // MDN: switch to the container lexer once per buffer; Scintilla
        // stops styling itself and we own the style bytes.
        if (!g_active) {
            g_savedLexer = static_cast<int>(npp::sciSend(SCI_GETLEXER));
            npp::sciSend(SCI_SETILEXER, 0, kSclexContainer);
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

        npp::sciSend(SCI_STARTSTYLING, 0, 0);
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
