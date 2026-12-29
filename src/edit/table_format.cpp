#include "edit/table_format.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

namespace mn::edit {
namespace {

// Trims ASCII spaces, tabs and a stray '\r' (raw CRLF lines sliced by callers
// that keep the line terminator).
std::string_view trimWhitespace(std::string_view s) {
    std::size_t begin = 0;
    std::size_t end = s.size();
    while (begin < end && (s[begin] == ' ' || s[begin] == '\t' || s[begin] == '\r')) {
        ++begin;
    }
    while (end > begin && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r')) {
        --end;
    }
    return s.substr(begin, end - begin);
}

// Cell-boundary spans of a table row. The splitting algorithm mirrors
// markdown-it's escapedSplit (preview/node_modules/markdown-it/lib/rules_block/
// table.js) so the formatter sees the same cells as the preview renderer:
//   - backslash escapes are counted in runs: "\\|" (even run) is a delimiter,
//     "\|" (odd run) is not, and the escape characters stay in the cell as
//     written;
//   - a '|' inside a backtick code span is not a delimiter, and an unclosed
//     backtick falls back to plain text (pipes after it split again).
// Returns the spans between delimiters (pair of offsets into `line`).
struct PipeSplit {
    std::vector<std::pair<std::size_t, std::size_t>> spans;
    bool foundDelimiter = false;
};

PipeSplit splitPipeSpans(std::string_view line) {
    PipeSplit out;
    std::size_t lastPos = 0;
    std::size_t escapes = 0;
    bool backTicked = false;
    std::size_t lastBackTick = 0;
    std::size_t pos = 0;
    while (pos < line.size()) {
        const char ch = line[pos];
        if (ch == '`') {
            if (backTicked) {
                // make \` close code sequence, but not open it;
                // the reason is: `\` is correct code block
                backTicked = false;
                lastBackTick = pos;
            } else if (escapes % 2 == 0) {
                backTicked = true;
                lastBackTick = pos;
            }
        } else if (ch == '|' && escapes % 2 == 0 && !backTicked) {
            out.spans.emplace_back(lastPos, pos);
            lastPos = pos + 1;
            out.foundDelimiter = true;
        }
        if (ch == '\\') {
            ++escapes;
        } else {
            escapes = 0;
        }
        ++pos;
        if (pos == line.size() && backTicked) {
            // Unclosed backtick: rescan from just after it as plain text.
            backTicked = false;
            pos = lastBackTick + 1;
        }
    }
    out.spans.emplace_back(lastPos, line.size());
    return out;
}

// Splits a line at every unescaped '|' using splitPipeSpans.
struct SplitLine {
    std::vector<std::string> segments;
    bool foundDelimiter = false;
};

SplitLine splitUnescapedPipes(std::string_view line) {
    const PipeSplit split = splitPipeSpans(line);
    SplitLine out;
    out.foundDelimiter = split.foundDelimiter;
    out.segments.reserve(split.spans.size());
    for (const auto& span : split.spans) {
        out.segments.emplace_back(line.substr(span.first, span.second - span.first));
    }
    return out;
}

struct RowCells {
    std::vector<std::string> cells;
    bool leadingPipe = false;
    bool trailingPipe = false;
};

// Parses one table row. Returns nullopt when the line has no unescaped pipe.
// Outer pipes are detected and removed; every cell is trimmed. A bare "|" row
// yields one empty cell (GFM reads it as a row of empty cells).
std::optional<RowCells> parseRow(std::string_view rawLine) {
    const std::string_view line = trimWhitespace(rawLine);
    if (line.empty()) {
        return std::nullopt;
    }
    const SplitLine split = splitUnescapedPipes(line);
    if (!split.foundDelimiter) {
        return std::nullopt;
    }
    RowCells out;
    out.leadingPipe = line.front() == '|';
    out.trailingPipe = line.back() == '|' && !split.segments.empty() &&
                       split.segments.back().empty();
    std::size_t begin = 0;
    std::size_t end = split.segments.size();
    if (out.leadingPipe && !split.segments.empty() && split.segments.front().empty()) {
        begin = 1;
    }
    if (out.trailingPipe && end > begin) {
        --end;
    }
    for (std::size_t i = begin; i < end; ++i) {
        out.cells.emplace_back(trimWhitespace(split.segments[i]));
    }
    // A bare "|" row has outer pipes around nothing: GFM reads it as one empty
    // cell, not as zero columns.
    if (out.cells.empty()) {
        out.cells.emplace_back();
    }
    return out;
}

// Validates and parses a GFM delimiter row: only '|', ':', '-' and spaces,
// at least one dash overall, and each cell matching "^:?-+:?$".
std::optional<std::vector<ColumnAlignment>> parseDelimiterRow(std::string_view rawLine) {
    const std::string_view line = trimWhitespace(rawLine);
    if (line.empty()) {
        return std::nullopt;
    }
    bool hasDash = false;
    for (const char ch : line) {
        if (ch == '-') {
            hasDash = true;
        } else if (ch != '|' && ch != ':' && ch != ' ' && ch != '\t') {
            return std::nullopt;
        }
    }
    if (!hasDash) {
        return std::nullopt;
    }
    // Delimiter rows have no escapes or code spans: plain split on '|'.
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = line.find('|', start);
        if (pos == std::string_view::npos) {
            parts.push_back(line.substr(start));
            break;
        }
        parts.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    std::size_t begin = 0;
    std::size_t end = parts.size();
    if (line.front() == '|') {
        begin = 1;
    }
    if (line.back() == '|' && end > begin) {
        --end;
    }
    std::vector<ColumnAlignment> alignments;
    for (std::size_t i = begin; i < end; ++i) {
        const std::string_view cell = trimWhitespace(parts[i]);
        if (cell.empty()) {
            return std::nullopt;
        }
        bool dashes = false;
        for (std::size_t k = 0; k < cell.size(); ++k) {
            const char ch = cell[k];
            if (ch == '-') {
                dashes = true;
            } else if (ch == ':') {
                // Colons are only allowed at the edges of a delimiter cell.
                if (k != 0 && k != cell.size() - 1) {
                    return std::nullopt;
                }
            } else {
                return std::nullopt;
            }
        }
        if (!dashes) {
            return std::nullopt;
        }
        const bool leftColon = cell.front() == ':';
        const bool rightColon = cell.back() == ':';
        if (leftColon && rightColon) {
            alignments.push_back(ColumnAlignment::Center);
        } else if (leftColon) {
            alignments.push_back(ColumnAlignment::Left);
        } else if (rightColon) {
            alignments.push_back(ColumnAlignment::Right);
        } else {
            alignments.push_back(ColumnAlignment::None);
        }
    }
    if (alignments.empty()) {
        return std::nullopt;
    }
    return alignments;
}

std::string trimCell(std::string_view cell) {
    const std::string_view trimmed = trimWhitespace(cell);
    return std::string(trimmed);
}

// Delimiter cell of exactly `width` characters: the alignment colons are
// counted inside the column width so the delimiter's trimmed content has the
// same width as the padded content cells. `width` is always at least
// kMinColumnWidth (3), so ":--", "--:" and ":-:" all have room.
std::string delimiterCell(ColumnAlignment alignment, int width) {
    const std::size_t total = static_cast<std::size_t>(width);
    switch (alignment) {
    case ColumnAlignment::Left:
        return ":" + std::string(total - 1, '-');
    case ColumnAlignment::Right:
        return std::string(total - 1, '-') + ":";
    case ColumnAlignment::Center:
        return ":" + std::string(total - 2, '-') + ":";
    case ColumnAlignment::None:
    default:
        return std::string(total, '-');
    }
}

} // namespace

bool lineHasUnescapedPipe(std::string_view line) {
    const std::string_view trimmed = trimWhitespace(line);
    if (trimmed.empty()) {
        return false;
    }
    return splitUnescapedPipes(trimmed).foundDelimiter;
}

int utf8Width(std::string_view text) {
    int width = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        std::size_t length = 1;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
        }
        bool valid = length > 1 && i + length <= text.size();
        std::uint32_t codePoint = 0;
        if (valid) {
            codePoint = lead & (length == 2 ? 0x1Fu : (length == 3 ? 0x0Fu : 0x07u));
            for (std::size_t k = 1; k < length; ++k) {
                const unsigned char cont = static_cast<unsigned char>(text[i + k]);
                if ((cont & 0xC0) != 0x80) {
                    valid = false;
                    break;
                }
                codePoint = (codePoint << 6) | (cont & 0x3Fu);
            }
        }
        if (valid) {
            // Reject overlong encodings, UTF-16 surrogates and out-of-range
            // code points — each such byte counts as one code point below.
            if ((length == 2 && codePoint < 0x80u) ||
                (length == 3 &&
                 (codePoint < 0x800u ||
                  (codePoint >= 0xD800u && codePoint <= 0xDFFFu))) ||
                (length == 4 && (codePoint < 0x10000u || codePoint > 0x10FFFFu))) {
                valid = false;
            }
        }
        if (valid) {
            ++width;
            i += length;
        } else {
            ++width;
            ++i;
        }
    }
    return width;
}

std::optional<GfmTable> parseTableBlock(const std::vector<std::string>& lines) {
    if (lines.size() < 2) {
        return std::nullopt;
    }
    // Every line of the block must be a pipe row (the block definition).
    for (const std::string& line : lines) {
        if (!parseRow(line).has_value()) {
            return std::nullopt;
        }
    }
    const std::optional<RowCells> headerRow = parseRow(lines[0]);
    const std::optional<std::vector<ColumnAlignment>> alignments = parseDelimiterRow(lines[1]);
    if (!headerRow || !alignments) {
        return std::nullopt;
    }
    // GFM: the header may not have more cells than the delimiter row.
    if (headerRow->cells.size() > alignments->size()) {
        return std::nullopt;
    }
    GfmTable table;
    table.header = headerRow->cells;
    table.alignments = *alignments;
    table.leadingPipe = headerRow->leadingPipe;
    table.trailingPipe = headerRow->trailingPipe;
    for (std::size_t i = 2; i < lines.size(); ++i) {
        const std::optional<RowCells> row = parseRow(lines[i]);
        if (!row) {
            return std::nullopt;
        }
        table.rows.push_back(row->cells);
    }
    return table;
}

std::vector<std::string> formatTable(const GfmTable& table) {
    // Effective column count: the widest of the delimiter row (alignment
    // source), the header and every data row. Extending rather than dropping
    // means a row with extra cells never loses content; the delimiter and the
    // header are padded so the formatted table is stable under re-parsing.
    std::size_t columnCount = std::max(table.header.size(), table.alignments.size());
    for (const std::vector<std::string>& row : table.rows) {
        columnCount = std::max(columnCount, row.size());
    }
    if (columnCount == 0) {
        return {};
    }

    std::vector<ColumnAlignment> alignments(columnCount, ColumnAlignment::None);
    for (std::size_t c = 0; c < table.alignments.size() && c < columnCount; ++c) {
        alignments[c] = table.alignments[c];
    }

    // Trim cells once and measure them in Unicode code points (not bytes).
    std::vector<std::vector<std::string>> rows;
    rows.reserve(table.rows.size() + 1);
    {
        std::vector<std::string> header(columnCount);
        for (std::size_t c = 0; c < columnCount; ++c) {
            header[c] = c < table.header.size() ? trimCell(table.header[c]) : std::string();
        }
        rows.push_back(std::move(header));
    }
    for (const std::vector<std::string>& row : table.rows) {
        std::vector<std::string> cells(columnCount);
        for (std::size_t c = 0; c < columnCount; ++c) {
            cells[c] = c < row.size() ? trimCell(row[c]) : std::string();
        }
        rows.push_back(std::move(cells));
    }

    std::vector<int> widths(columnCount, kMinColumnWidth);
    for (const std::vector<std::string>& row : rows) {
        for (std::size_t c = 0; c < columnCount; ++c) {
            widths[c] = std::max(widths[c], utf8Width(row[c]));
        }
    }

    // Reassembles one row with the header's pipe style:
    //   both pipes : "| a | b |"
    //   leading    : "| a | b"   (last cell is not right-padded)
    //   trailing   : "a | b |"
    //   neither    : "a | b"
    const auto renderRow = [&](const std::vector<std::string>& cells, bool delimiterRow) {
        std::string out;
        if (table.leadingPipe) {
            out += "| ";
        }
        for (std::size_t c = 0; c < columnCount; ++c) {
            if (c > 0) {
                out += " | ";
            }
            const bool last = c + 1 == columnCount;
            if (delimiterRow) {
                out += delimiterCell(alignments[c], widths[c]);
            } else if (last && !table.trailingPipe) {
                // No trailing pipe: leave the last cell ragged to avoid
                // trailing whitespace.
                out += cells[c];
            } else {
                out += cells[c];
                out.append(static_cast<std::size_t>(widths[c] - utf8Width(cells[c])), ' ');
            }
        }
        if (table.trailingPipe) {
            out += " |";
        }
        return out;
    };

    std::vector<std::string> result;
    result.reserve(rows.size() + 1);
    result.push_back(renderRow(rows[0], false));
    result.push_back(renderRow({}, true));
    for (std::size_t i = 1; i < rows.size(); ++i) {
        result.push_back(renderRow(rows[i], false));
    }
    return result;
}

std::optional<TableBlock> findTableBlockAtCursor(std::string_view text, std::size_t cursorOffset) {
    if (text.empty()) {
        return std::nullopt;
    }
    struct LineSpan {
        std::size_t start = 0;
        std::size_t end = 0; // exclusive, before the line terminator
        std::string eol;
    };
    std::vector<LineSpan> lines;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t nl = text.find_first_of("\r\n", pos);
        if (nl == std::string_view::npos) {
            lines.push_back({pos, text.size(), {}});
            break;
        }
        std::size_t eolLength = 1;
        if (text[nl] == '\r' && nl + 1 < text.size() && text[nl + 1] == '\n') {
            eolLength = 2;
        }
        lines.push_back({pos, nl, std::string(text.substr(nl, eolLength))});
        pos = nl + eolLength;
    }
    if (lines.empty()) {
        return std::nullopt;
    }

    // Which line owns the cursor byte offset? A cursor at a line's content end
    // (just before its EOL) belongs to that line; a cursor at EOF belongs to
    // the last line only when the document does not end with a line break.
    std::size_t cursorLine = lines.size();
    if (cursorOffset >= text.size()) {
        const LineSpan& last = lines.back();
        if (last.end == text.size() && last.eol.empty()) {
            cursorLine = lines.size() - 1;
        } else {
            return std::nullopt;
        }
    } else {
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (cursorOffset <= lines[i].end) {
                if (cursorOffset >= lines[i].start) {
                    cursorLine = i;
                } else if (i > 0) {
                    cursorLine = i - 1;
                }
                break;
            }
        }
        if (cursorLine == lines.size()) {
            return std::nullopt;
        }
    }

    const auto lineText = [&](std::size_t i) {
        return text.substr(lines[i].start, lines[i].end - lines[i].start);
    };
    if (!lineHasUnescapedPipe(lineText(cursorLine))) {
        return std::nullopt;
    }

    // Maximal run of consecutive lines that each contain an unescaped pipe.
    std::size_t first = cursorLine;
    std::size_t last = cursorLine;
    while (first > 0 && lineHasUnescapedPipe(lineText(first - 1))) {
        --first;
    }
    while (last + 1 < lines.size() && lineHasUnescapedPipe(lineText(last + 1))) {
        ++last;
    }

    std::vector<std::string> rawLines;
    rawLines.reserve(last - first + 1);
    for (std::size_t i = first; i <= last; ++i) {
        rawLines.emplace_back(lineText(i));
    }
    const std::optional<GfmTable> parsed = parseTableBlock(rawLines);
    if (!parsed) {
        return std::nullopt;
    }

    TableBlock block;
    block.startOffset = lines[first].start;
    block.endOffset = lines[last].end;
    block.startLine = first;
    block.endLine = last;
    block.eol = lines[first].eol.empty() ? std::string("\n") : lines[first].eol;
    block.table = *parsed;
    return block;
}

namespace {

struct CellSpan {
    std::size_t start = 0;
    std::size_t end = 0;
};

// Content spans (trimmed cells) of `rawLine`, relative to rawLine's start.
// Mirrors parseRow: outer pipes are dropped, a bare "|" is one empty cell.
// Uses the same markdown-it-compatible splitter as parseRow above, so code
// spans / escaped pipes map the cursor to the same cell the formatter used.
std::vector<CellSpan> cellContentSpans(std::string_view rawLine) {
    const std::string_view line = trimWhitespace(rawLine);
    const std::size_t base = static_cast<std::size_t>(line.data() - rawLine.data());
    const PipeSplit split = splitPipeSpans(line);
    if (!split.foundDelimiter) {
        return {};
    }
    std::size_t begin = 0;
    std::size_t end = split.spans.size();
    if (line.front() == '|' && !split.spans.empty() && split.spans.front().second == 0) {
        begin = 1;
    }
    if (line.back() == '|' && end > begin && split.spans.back().first == line.size()) {
        --end;
    }
    std::vector<CellSpan> spans;
    for (std::size_t i = begin; i < end; ++i) {
        std::size_t segStart = split.spans[i].first;
        std::size_t segEnd = split.spans[i].second;
        while (segStart < segEnd && (line[segStart] == ' ' || line[segStart] == '\t')) {
            ++segStart;
        }
        while (segEnd > segStart && (line[segEnd - 1] == ' ' || line[segEnd - 1] == '\t')) {
            --segEnd;
        }
        spans.push_back({base + segStart, base + segEnd});
    }
    if (spans.empty()) {
        spans.push_back({base, base});
    }
    return spans;
}

// Maps a byte offset inside one original line to the formatted line: the
// cursor stays in the same cell and at the same offset inside its trimmed
// content (clamped to the content bounds). Whitespace next to a pipe maps to
// the nearest cell edge.
std::size_t mapLineOffset(std::string_view rawLine, std::size_t localOffset,
                          std::string_view formattedLine) {
    const std::vector<CellSpan> original = cellContentSpans(rawLine);
    const std::vector<CellSpan> formatted = cellContentSpans(formattedLine);
    if (original.empty() || formatted.empty()) {
        return std::min(localOffset, formattedLine.size());
    }
    std::size_t cell = 0;
    std::size_t within = 0;
    for (std::size_t i = 0; i < original.size(); ++i) {
        if (localOffset < original[i].start) {
            if (i == 0) {
                cell = 0;
                within = 0;
            } else {
                cell = i - 1;
                within = original[i - 1].end - original[i - 1].start;
            }
            break;
        }
        if (localOffset <= original[i].end) {
            cell = i;
            within = localOffset - original[i].start;
            break;
        }
        if (i + 1 == original.size()) {
            cell = i;
            within = original[i].end - original[i].start;
        }
    }
    cell = std::min(cell, formatted.size() - 1);
    const std::size_t formattedLength = formatted[cell].end - formatted[cell].start;
    within = std::min(within, formattedLength);
    return formatted[cell].start + within;
}

} // namespace

std::optional<TableFormatEdit> formatTableAtCursor(std::string_view text,
                                                    std::size_t cursorOffset) {
    const std::optional<TableBlock> block = findTableBlockAtCursor(text, cursorOffset);
    if (!block) {
        return std::nullopt;
    }

    // Original raw lines of the block (without terminators), with byte starts
    // and each line's own terminator. Scanning the text directly (rather than
    // trusting block->eol) keeps offsets correct even when a block mixes LF
    // and CRLF lines.
    struct RawLine {
        std::string_view text;
        std::size_t start = 0;
        std::string eol;
    };
    std::vector<RawLine> rawLines;
    std::size_t lineStart = block->startOffset;
    for (std::size_t line = block->startLine; line <= block->endLine; ++line) {
        std::size_t lineEnd = lineStart;
        while (lineEnd < text.size() && text[lineEnd] != '\r' && text[lineEnd] != '\n') {
            ++lineEnd;
        }
        std::string eol;
        std::size_t nextStart = lineEnd;
        if (lineEnd < text.size()) {
            if (text[lineEnd] == '\r' && lineEnd + 1 < text.size() && text[lineEnd + 1] == '\n') {
                eol = "\r\n";
                nextStart = lineEnd + 2;
            } else {
                eol = text.substr(lineEnd, 1);
                nextStart = lineEnd + 1;
            }
        }
        rawLines.push_back({text.substr(lineStart, lineEnd - lineStart), lineStart, eol});
        lineStart = nextStart;
    }
    const std::vector<std::string> formatted = formatTable(block->table);
    if (formatted.size() != rawLines.size()) {
        // One formatted row per original block line — a mismatch means the
        // block and the formatted table disagree; refuse to edit.
        return std::nullopt;
    }

    std::string replacement;
    std::vector<std::size_t> rowOffsets;
    rowOffsets.reserve(formatted.size());
    for (std::size_t i = 0; i < formatted.size(); ++i) {
        rowOffsets.push_back(replacement.size());
        replacement += formatted[i];
        if (i + 1 < formatted.size()) {
            // Keep the original line's terminator; the range ends before the
            // last line's terminator, so the last EOL is never rewritten.
            replacement += rawLines[i].eol.empty() ? block->eol : rawLines[i].eol;
        }
    }

    // Row of the cursor: the last row whose start is <= cursorOffset.
    std::size_t rowIndex = 0;
    for (std::size_t i = 0; i < rawLines.size(); ++i) {
        if (cursorOffset >= rawLines[i].start) {
            rowIndex = i;
        }
    }
    const std::size_t localOffset =
        cursorOffset >= rawLines[rowIndex].start ? cursorOffset - rawLines[rowIndex].start : 0;
    const std::size_t mappedLocal =
        mapLineOffset(rawLines[rowIndex].text,
                      std::min(localOffset, rawLines[rowIndex].text.size()),
                      formatted[rowIndex]);

    TableFormatEdit edit;
    edit.startOffset = block->startOffset;
    edit.endOffset = block->endOffset;
    edit.replacement = std::move(replacement);
    edit.mappedCursorOffset = block->startOffset + rowOffsets[rowIndex] + mappedLocal;
    return edit;
}

} // namespace mn::edit
