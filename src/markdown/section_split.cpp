#include "markdown/section_split.h"

#include <algorithm>

namespace mn::markdown {
namespace {

constexpr int kMaxHeadingLevel = 6;

struct Line {
    std::string_view text; // without the trailing newline
    int64_t offset;        // byte offset of the line start in the document
    int number;            // 0-based
};

bool isBlank(std::string_view line) {
    return line.find_first_not_of(" \t") == std::string_view::npos;
}

// ATX heading: 1..6 '#' followed by a space, tab, or end of line.
bool isAtxHeading(std::string_view line) {
    size_t i = 0;
    while (i < line.size() && line[i] == '#') {
        ++i;
    }
    if (i == 0 || i > static_cast<size_t>(kMaxHeadingLevel)) {
        return false;
    }
    return i == line.size() || line[i] == ' ' || line[i] == '\t';
}

// Setext underline: non-empty run of only `ch` (possibly padded with spaces/tabs).
bool isSetextUnderline(std::string_view line, char ch) {
    size_t i = 0;
    while (i < line.size() && line[i] == ch) {
        ++i;
    }
    if (i == 0) {
        return false;
    }
    return line.substr(i).find_first_not_of(" \t") == std::string_view::npos;
}

// Fence opening: 3+ backticks or tildes, optionally followed by an info string.
bool isFenceOpen(std::string_view line, char& fenceCh, int& fenceLen) {
    if (line.empty() || (line[0] != '`' && line[0] != '~')) {
        return false;
    }
    const char ch = line[0];
    size_t i = 0;
    while (i < line.size() && line[i] == ch) {
        ++i;
    }
    if (i < 3) {
        return false;
    }
    fenceCh = ch;
    fenceLen = static_cast<int>(i);
    return true;
}

// A fence close matches the opening char, is at least as long, nothing but
// whitespace follows.
bool isFenceClose(std::string_view line, char fenceCh, int fenceLen) {
    size_t i = 0;
    while (i < line.size() && line[i] == fenceCh) {
        ++i;
    }
    if (static_cast<int>(i) < fenceLen) {
        return false;
    }
    return line.substr(i).find_first_not_of(" \t") == std::string_view::npos;
}

std::vector<Line> splitLines(std::string_view text) {
    std::vector<Line> lines;
    int64_t offset = 0;
    int number = 0;
    while (offset <= static_cast<int64_t>(text.size())) {
        const auto nl = text.find('\n', static_cast<size_t>(offset));
        const auto lineEnd = (nl == std::string_view::npos) ? text.size() : nl;
        std::string_view line = text.substr(
            static_cast<size_t>(offset), lineEnd - static_cast<size_t>(offset));
        // MDN: strip a trailing '\r' (CRLF files) — the classifiers below
        // treat '\r' as regular text, so "```\r" would never close a fence
        // and "\r" would not count as a blank line.
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.push_back({line, offset, number});
        ++number;
        if (nl == std::string_view::npos) {
            break;
        }
        offset = static_cast<int64_t>(nl) + 1;
    }
    return lines;
}

} // namespace

int countLines(std::string_view text) {
    // Scintilla's rule: '\n' separates lines; an empty document still has one
    // (empty) line and a trailing newline starts another line.
    return static_cast<int>(std::count(text.begin(), text.end(), '\n')) + 1;
}

std::vector<Heading> findHeadings(std::string_view text) {
    std::vector<Heading> headings;
    const auto lines = splitLines(text);

    bool inFence = false;
    char fenceCh = 0;
    int fenceLen = 0;

    bool prevNonBlank = false;
    int64_t prevOffset = 0;
    int prevNumber = 0;

    for (const Line& line : lines) {
        if (inFence) {
            if (isFenceClose(line.text, fenceCh, fenceLen)) {
                inFence = false;
            }
            // Fence content is opaque: an underline right after it is plain text.
            prevNonBlank = false;
            continue;
        }

        char fc = 0;
        int fl = 0;
        if (isFenceOpen(line.text, fc, fl)) {
            inFence = true;
            fenceCh = fc;
            fenceLen = fl;
            prevNonBlank = false;
            continue;
        }

        if (isAtxHeading(line.text)) {
            int level = 0;
            while (level < static_cast<int>(line.text.size()) &&
                   line.text[static_cast<size_t>(level)] == '#') {
                ++level;
            }
            headings.push_back({line.number, level, line.offset});
            prevNonBlank = false;
            continue;
        }

        // Setext heading: '='/'-' underline following a non-blank paragraph line.
        // The heading starts on the PREVIOUS line.
        if (prevNonBlank &&
            (isSetextUnderline(line.text, '=') ||
             isSetextUnderline(line.text, '-'))) {
            const int level = isSetextUnderline(line.text, '=') ? 1 : 2;
            headings.push_back({prevNumber, level, prevOffset});
            prevNonBlank = false;
            continue;
        }

        prevNonBlank = !isBlank(line.text);
        prevOffset = line.offset;
        prevNumber = line.number;
    }
    return headings;
}

std::vector<Section> splitSections(std::string_view text) {
    std::vector<Section> sections;
    const auto lines = splitLines(text);
    const std::vector<Heading> headings = findHeadings(text);

    int64_t sectionStart = 0;
    int sectionStartLine = 0;
    for (const Heading& h : headings) {
        if (h.offset > sectionStart) {
            sections.push_back({sectionStart, h.offset, sectionStartLine, h.line});
        }
        sectionStart = h.offset;
        sectionStartLine = h.line;
    }
    if (static_cast<int64_t>(text.size()) > sectionStart) {
        sections.push_back({sectionStart, static_cast<int64_t>(text.size()), sectionStartLine,
                            static_cast<int>(lines.size())});
    }
    return sections;
}

} // namespace mn::markdown
