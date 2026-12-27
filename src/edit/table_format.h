// MarkdownNative — GFM table reformatting (backlog P1.8, "Format Table").
// Pure logic over UTF-8 strings/lines: no Notepad++/Scintilla dependency.
//
// A table block is a maximal run of consecutive lines that each contain at
// least one unescaped '|'. The run is a table only when its second line is a
// GFM delimiter row (cells matching ":?-+:?", i.e. only '|', ':', '-', spaces
// and at least one dash) and the header has no more cells than the delimiter.
// The header is the first line; data rows are all lines after the delimiter.
//
// Column widths are measured in Unicode code points (UTF-8 decoded), NOT in
// bytes and NOT in terminal display cells: a combining mark or a wide CJK
// glyph / emoji is one code point, so such tables can still look misaligned
// in a monospace font. Code-point widths are the agreed simplification.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mn::edit {

// Minimum number of dashes in a delimiter cell (and therefore the minimum
// column width). ":---", ":---:" and "---:" need one or two extra columns for
// the alignment colons.
inline constexpr int kMinColumnWidth = 3;

enum class ColumnAlignment { None, Left, Right, Center };

// Parsed GFM table. Cell text is trimmed; an escaped pipe ("\|") stays in the
// cell as written. Alignments come from the delimiter row. leadingPipe /
// trailingPipe reflect the header's style ("| a | b |" vs "a | b").
struct GfmTable {
    std::vector<std::string> header;
    std::vector<ColumnAlignment> alignments;
    std::vector<std::vector<std::string>> rows;
    bool leadingPipe = false;
    bool trailingPipe = false;
};

// Width of `text` in Unicode code points (invalid bytes count as one each).
int utf8Width(std::string_view text);

// True when `line` contains at least one unescaped '|' (a pipe preceded by an
// even run of backslashes). This is the "row belongs to a table block"
// predicate used both to find block boundaries and to test individual lines.
bool lineHasUnescapedPipe(std::string_view line);

// Parses one candidate block (raw lines without line terminators; a trailing
// '\r' is tolerated). Returns std::nullopt unless the block is a valid GFM
// table per the rules above.
std::optional<GfmTable> parseTableBlock(const std::vector<std::string>& lines);

// Formats a parsed table: cells are trimmed and padded to the column width,
// the delimiter row is rebuilt with the original alignments, and rows are
// joined as "| cell | cell |" (or "cell | cell" when the header had no outer
// pipes). The last cell is not right-padded when the table has no trailing
// pipe, so no trailing whitespace is produced. Columns are the header plus
// any extra cells present in data rows (never dropped); shorter rows are
// padded with empty cells.
std::vector<std::string> formatTable(const GfmTable& table);

// Located table block inside a document.
struct TableBlock {
    std::size_t startOffset = 0; // byte offset of the first line start
    std::size_t endOffset = 0;   // byte offset of the last line end (before EOL)
    std::size_t startLine = 0;   // 0-based
    std::size_t endLine = 0;     // 0-based, inclusive
    std::string eol;             // line terminator used by the block
    GfmTable table;
};

// Finds the table block containing `cursorOffset` (a byte offset into `text`).
// A position at the end of a line's content (before its terminator) belongs
// to that line. Returns std::nullopt when the cursor is not inside a complete
// table (no-op for the command). Handles LF, CRLF and lone CR.
std::optional<TableBlock> findTableBlockAtCursor(std::string_view text,
                                                 std::size_t cursorOffset);

// Replacement to apply to a document (start/end are byte offsets into the
// original text; end is exclusive). `mappedCursorOffset` is the caret position
// after the replacement, keeping the cursor on the same row and in the same
// cell as the input `cursorOffset` (see formatTableAtCursor).
struct TableFormatEdit {
    std::size_t startOffset = 0;
    std::size_t endOffset = 0;
    std::string replacement;
    std::size_t mappedCursorOffset = 0;
};

// Full pure-logic pipeline for the "Format Table" command: locate the table
// block at `cursorOffset`, format it, and return the replacement plus the
// mapped cursor position. std::nullopt when the cursor is not inside a valid
// table (the command is a no-op).
std::optional<TableFormatEdit> formatTableAtCursor(std::string_view text,
                                                   std::size_t cursorOffset);

} // namespace mn::edit
