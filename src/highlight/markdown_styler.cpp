// MarkdownNative — Markdown source styler implementation (M5, ADR-0002).
#include "highlight/markdown_styler.h"

#include <cctype>

namespace mn::highlight {
namespace {

// MDN: inline scanner — emphasis/strong/code/links within one line.
// Declared before styleLine which calls it.
void inlinePass(std::string_view line, int docStart, std::vector<StyleRun>& runs);

// MDN: coalesce adjacent runs with equal style so SCI_SETSTYLING calls stay
// few (each call is a message to the Scintilla control).
void emitRun(std::vector<StyleRun>& runs, int start, int end, int style) {
    if (end <= start) {
        return;
    }
    if (!runs.empty() && runs.back().style == style &&
        runs.back().start + runs.back().length == start) {
        runs.back().length += end - start;
        return;
    }
    runs.push_back(StyleRun{start, end - start, style});
}

bool isSpace(unsigned char c) { return c == ' ' || c == '\t'; }

// MDN: fence detection shared with section_split.cpp semantics: ``` or ~~~
// (3+), possibly indented up to 3 spaces.
int fenceMarkerLength(std::string_view line) {
    size_t i = 0;
    while (i < line.size() && i < 3 && line[i] == ' ') ++i;
    const char c = i < line.size() ? line[i] : '\0';
    if (c != '`' && c != '~') return 0;
    size_t j = i;
    while (j < line.size() && line[j] == c) ++j;
    return (j - i >= 3) ? static_cast<int>(j - i) : 0;
}

// ATX heading: 0-3 spaces, 1-6 '#', then space or EOL.
int atxHeadingLevel(std::string_view line) {
    size_t i = 0;
    while (i < line.size() && i < 3 && line[i] == ' ') ++i;
    int level = 0;
    while (i < line.size() && line[i] == '#' && level < 6) { ++i; ++level; }
    if (level == 0) return 0;
    if (i >= line.size() || line[i] == ' ' || line[i] == '\t') return level;
    return 0;
}

// MDN: style one logical line (without its EOL) starting at docStart.
// Returns the style applied to the whole-line content when the line is a
// block construct (heading/code/quote), or -1 when inline styling should run.
void styleLine(std::string_view line, int docStart, std::vector<StyleRun>& runs,
               bool inFence, int setextLevel) {
    const int lineLen = static_cast<int>(line.size());
    const int end = docStart + lineLen;

    if (inFence) {
        // MDN: closing fence line inside a fence — marker + info string.
        const int fl = fenceMarkerLength(line);
        if (fl > 0) {
            emitRun(runs, docStart, docStart + fl, kStyleMarker);
            emitRun(runs, docStart + fl, end, kStyleCode);
            return;
        }
        // Fence content: code style for everything.
        emitRun(runs, docStart, end, kStyleCode);
        return;
    }

    // Fence opening line: marker is grey, rest is code-styled.
    const int fenceLen = fenceMarkerLength(line);
    if (fenceLen > 0) {
        emitRun(runs, docStart, docStart + fenceLen, kStyleMarker);
        emitRun(runs, docStart + fenceLen, end, kStyleCode);
        return;
    }

    // Setext underline after a paragraph: whole line marker-styled.
    if (setextLevel > 0) {
        emitRun(runs, docStart, end, kStyleMarker);
        return;
    }

    const int heading = atxHeadingLevel(line);
    if (heading > 0) {
        size_t i = 0;
        while (i < line.size() && i < 3 && line[i] == ' ') ++i;
        size_t hashes = i;
        while (hashes < line.size() && line[hashes] == '#') ++hashes;
        // MDN: closing hashes are also markers (commonmark allows # ##).
        size_t contentEnd = line.size();
        while (contentEnd > hashes && (line[contentEnd - 1] == ' ' ||
                                       line[contentEnd - 1] == '#')) {
            --contentEnd;
        }
        emitRun(runs, docStart, docStart + static_cast<int>(hashes), kStyleMarker);
        emitRun(runs, docStart + static_cast<int>(hashes),
                docStart + static_cast<int>(contentEnd), kStyleHeading);
        emitRun(runs, docStart + static_cast<int>(contentEnd), end, kStyleMarker);
        return;
    }

    // Block quote / list prefix: leading markers grey, rest default.
    size_t i = 0;
    int prefixStyle = -1;
    size_t afterPrefix = 0;

    // Quote prefix (possibly several).
    while (i < line.size()) {
        if (line[i] == '>') {
            prefixStyle = kStyleQuote;
            ++i;
            if (i < line.size() && line[i] == ' ') ++i;
            afterPrefix = i;
            continue;
        }
        if (i < 3 && line[i] == ' ') { ++i; continue; }
        break;
    }

    // List marker (task list included).
    if (prefixStyle == -1) {
        size_t j = i;
        while (j < line.size() && line[j] >= '0' && line[j] <= '9') ++j;
        if (j < line.size() && line[j] == '.' && j + 1 < line.size() &&
            line[j + 1] == ' ') {
            // ordered list "1. "
            emitRun(runs, docStart, docStart + static_cast<int>(j + 2), kStyleMarker);
            afterPrefix = j + 2;
            prefixStyle = kStyleMarker;
        } else if (j == i && i < line.size() &&
                   (line[i] == '-' || line[i] == '*' || line[i] == '+') &&
                   i + 1 < line.size() && line[i + 1] == ' ') {
            emitRun(runs, docStart, docStart + static_cast<int>(i + 2), kStyleMarker);
            afterPrefix = i + 2;
            prefixStyle = kStyleMarker;
        }
    }

    if (prefixStyle == kStyleQuote) {
        // Quote: '>' prefix grey, rest of the line quote-styled.
        emitRun(runs, docStart, docStart + static_cast<int>(afterPrefix), kStyleMarker);
        emitRun(runs, docStart + static_cast<int>(afterPrefix), end, kStyleQuote);
        return;
    }

    // List item: run the inline scanner over the content after the marker.
    if (prefixStyle == kStyleMarker && afterPrefix > 0 &&
        static_cast<int>(afterPrefix) < lineLen) {
        inlinePass(line.substr(afterPrefix),
                   docStart + static_cast<int>(afterPrefix), runs);
        return;
    }

    // Inline styling for plain content lines.
    inlinePass(line, docStart, runs);
}

// MDN: inline scanner — emphasis/strong/code/links within one line.
void inlinePass(std::string_view line, int docStart, std::vector<StyleRun>& runs) {
    size_t i = 0;
    while (i < line.size()) {
        const char c = line[i];
        if (c == '`') {
            // Inline code: `...` (single backticks, no spanning).
            size_t j = i + 1;
            while (j < line.size() && line[j] != '`') ++j;
            if (j < line.size()) {
                emitRun(runs, docStart + static_cast<int>(i),
                        docStart + static_cast<int>(j + 1), kStyleCode);
                i = j + 1;
                continue;
            }
        } else if (c == '*' || c == '_') {
            // Emphasis / strong: **, __ (strong); *, _ (emphasis).
            size_t j = i;
            while (j < line.size() && line[j] == c) ++j;
            const size_t markerLen = j - i;
            if (markerLen == 2 || markerLen == 1) {
                // Find the matching close.
                size_t k = j;
                while (k < line.size()) {
                    if (line[k] == c) {
                        size_t m = k;
                        while (m < line.size() && line[m] == c) ++m;
                        if (m - k == markerLen) break;
                        k = m;
                    } else {
                        ++k;
                    }
                }
                if (k < line.size()) {
                    const int style = markerLen == 2 ? kStyleStrong : kStyleEmphasis;
                    emitRun(runs, docStart + static_cast<int>(i),
                            docStart + static_cast<int>(j), kStyleMarker);
                    emitRun(runs, docStart + static_cast<int>(j),
                            docStart + static_cast<int>(k), style);
                    emitRun(runs, docStart + static_cast<int>(k),
                            docStart + static_cast<int>(k + markerLen), kStyleMarker);
                    i = k + markerLen;
                    continue;
                }
            }
        } else if (c == '[') {
            // MDN: task-list checkbox [ ] / [x] / [X] — link-styled group.
            if (i + 3 < line.size() && line[i + 1] == ' ' && line[i + 2] == ']' &&
                (line[i + 3] == ' ' || i + 4 == line.size())) {
                emitRun(runs, docStart + static_cast<int>(i),
                        docStart + static_cast<int>(i + 3), kStyleLink);
                i += 3;
                continue;
            }
            if (i + 3 < line.size() &&
                (line[i + 1] == 'x' || line[i + 1] == 'X') && line[i + 2] == ']' &&
                (line[i + 3] == ' ' || i + 4 == line.size())) {
                emitRun(runs, docStart + static_cast<int>(i),
                        docStart + static_cast<int>(i + 3), kStyleLink);
                i += 3;
                continue;
            }
            // Link: [text](url) or ![alt](url).
            size_t j = i + 1;
            while (j < line.size() && line[j] != ']') ++j;
            if (j < line.size() && j + 1 < line.size() && line[j + 1] == '(') {
                size_t k = j + 2;
                while (k < line.size() && line[k] != ')') ++k;
                if (k < line.size()) {
                    emitRun(runs, docStart + static_cast<int>(i),
                            docStart + static_cast<int>(j + 1), kStyleLink);
                    emitRun(runs, docStart + static_cast<int>(j + 1),
                            docStart + static_cast<int>(k + 1), kStyleMarker);
                    i = k + 1;
                    continue;
                }
            }
        }
        ++i;
    }
}

} // namespace

std::vector<StyleRun> styleMarkdown(std::string_view text) {
    std::vector<StyleRun> raw;
    bool inFence = false;
    size_t pos = 0;

    // MDN: previous non-blank line for setext underline detection.
    std::string_view prevLine;
    bool prevBlank = true;

    while (pos <= text.size()) {
        const size_t eol = text.find('\n', pos);
        const std::string_view line = text.substr(pos, eol == std::string_view::npos
                                                          ? text.size() - pos
                                                          : eol - pos);
        const int docStart = static_cast<int>(pos);

        // Trim a trailing '\r' (CRLF docs).
        std::string_view clean = line;
        if (!clean.empty() && clean.back() == '\r') {
            clean.remove_suffix(1);
        }

        // Setext underline: previous line is paragraph text.
        bool setext = false;
        if (!inFence && !prevBlank && !prevLine.empty()) {
            const int fl = fenceMarkerLength(clean);
            if (fl == 0) {
                if (!clean.empty() && (clean[0] == '=' || clean[0] == '-')) {
                    size_t j = 1;
                    while (j < clean.size() && clean[j] == clean[0]) ++j;
                    if (j == clean.size() && clean.size() >= 1) {
                        setext = clean[0] == '=' ? 1 : 2;
                    }
                }
            }
        }

        styleLine(clean, docStart, raw, inFence, setext);

        // MDN: fence toggling by line type.
        const int fl = fenceMarkerLength(clean);
        if (fl > 0) inFence = !inFence;
        prevBlank = clean.empty() || (clean.find_first_not_of(" \t") ==
                                      std::string_view::npos);
        prevLine = clean;

        if (eol == std::string_view::npos) break;
        pos = eol + 1;
    }

    // MDN: gap-fill — runs must cover [0, size) with no holes (the EOL bytes
    // after styled lines are not emitted by styleLine). Fill gaps with the
    // default style, then coalesce adjacent equal-style runs.
    std::vector<StyleRun> runs;
    int covered = 0;
    const int total = static_cast<int>(text.size());
    auto push = [&runs](int start, int end, int style) {
        if (end <= start) return;
        if (!runs.empty() && runs.back().style == style &&
            runs.back().start + runs.back().length == start) {
            runs.back().length += end - start;
            return;
        }
        runs.push_back(StyleRun{start, end - start, style});
    };
    for (const StyleRun& r : raw) {
        if (r.start > covered) push(covered, r.start, kStyleDefault);
        push(r.start, r.start + r.length, r.style);
        covered = r.start + r.length;
    }
    if (covered < total) push(covered, total, kStyleDefault);

    return runs;
}

} // namespace mn::highlight
