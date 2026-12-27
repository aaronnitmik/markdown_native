// MarkdownNative — Markdown source styler (M5, ADR-0002).
// Port of StackEdit markdownHighlighting.scss semantics to Scintilla styles.
//
// Pure string analysis, no Scintilla dependency: the scanner maps each byte
// of a markdown document to one of the fixed style slots (kStyle* below).
// editor_highlight.cpp applies the runs via SCI_STARTSTYLING/SCI_SETSTYLING.
//
// MDN: single-pass line-oriented scanner. Inline spans (emphasis, code,
// links) are detected on the line they start; multi-line constructs that
// matter (fences, setext underlines, GFM table header/delimiter rows) are
// handled with the same fence tracking rules as markdown/section_split.cpp.

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace mn::highlight {

// MDN: fixed style slots (ADR-0002). 0..STYLE_DEFAULT palette indices we own
// while the markdown buffer is container-styled. Slot 0 stays the default
// text style; the rest is markdown-specific.
constexpr int kStyleDefault = 0;
constexpr int kStyleHeading = 1;     // heading text (not the #'s)
constexpr int kStyleMarker = 2;      // service characters: #, **, -, >, ` markers
constexpr int kStyleEmphasis = 3;   // *italic* text
constexpr int kStyleStrong = 4;     // **bold** text
constexpr int kStyleCode = 5;       // fenced code block content (mono + background)
constexpr int kStyleQuote = 6;      // blockquote text
constexpr int kStyleLink = 7;       // link text / url
// MDN: rev.3 slots (ADR-0002 rev.3, backlog P1.1). 0..7 keep their old
// meanings; 8..10 are additive and fit well inside STYLE_MAX (255).
constexpr int kStyleStrikethrough = 8;  // ~~text~~ content (indicator INDIC_STRIKE)
constexpr int kStyleCodeInline = 9;     // `inline code` (mono, no background)
constexpr int kStyleFenceInfo = 10;     // fence info-string (language name)

// One styled run: [start, start+length) in document coordinates.
struct StyleRun {
    int start;
    int length;
    int style;
};

// Scans a full document and produces the styled runs. Input is UTF-8
// (Scintilla document bytes; offsets are byte positions).
std::vector<StyleRun> styleMarkdown(std::string_view text);

} // namespace mn::highlight
