// Unit tests for the GFM "Format Table" pure logic (backlog P1.8).
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "edit/table_format.h"

namespace mn::edit {
namespace {

std::vector<std::string> formatLines(const std::vector<std::string>& lines) {
    const std::optional<GfmTable> table = parseTableBlock(lines);
    if (!table) {
        return {};
    }
    return formatTable(*table);
}

// Applies the Format Table pipeline to a full document and returns the new
// document text (or nullopt when the command would be a no-op).
std::optional<std::string> applyFormatCommand(const std::string& doc, std::size_t cursor) {
    const std::optional<TableFormatEdit> edit = formatTableAtCursor(doc, cursor);
    if (!edit) {
        return std::nullopt;
    }
    std::string out = doc.substr(0, edit->startOffset);
    out += edit->replacement;
    out += doc.substr(edit->endOffset);
    return out;
}

} // namespace

TEST(TableFormat, TwoByTwo) {
    const std::vector<std::string> lines = {
        "| Name | Age |",
        "| --- | --- |",
        "| Alice | 30 |",
        "| Bob | 7 |",
    };
    const std::vector<std::string> expected = {
        "| Name  | Age |",
        "| ----- | --- |",
        "| Alice | 30  |",
        "| Bob   | 7   |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, AlignmentsPreserved) {
    const std::vector<std::string> lines = {
        "| Left | Center | Right |",
        "| :--- | :---: | ---: |",
        "| a | b | c |",
    };
    const std::vector<std::string> expected = {
        "| Left | Center | Right |",
        "| :--- | :----: | ----: |",
        "| a    | b      | c     |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, AlignmentOnlyDelimiterRowIsNotReformattedAway) {
    // Bare alignment markers on short columns: the column widens to at least
    // kMinColumnWidth so the colons still fit (":-:" = 3 chars).
    const std::vector<std::string> lines = {
        "a | b | c",
        ":-: | ---: | :---",
        "1 | 2 | 3",
    };
    const auto table = parseTableBlock(lines);
    ASSERT_TRUE(table.has_value());
    ASSERT_EQ(table->alignments.size(), 3u);
    EXPECT_EQ(table->alignments[0], ColumnAlignment::Center);
    EXPECT_EQ(table->alignments[1], ColumnAlignment::Right);
    EXPECT_EQ(table->alignments[2], ColumnAlignment::Left);
    const std::vector<std::string> expected = {
        "a   | b   | c",
        ":-: | --: | :--",
        "1   | 2   | 3",
    };
    EXPECT_EQ(formatTable(*table), expected);
}

TEST(TableFormat, DifferentCellWidths) {
    const std::vector<std::string> lines = {
        "| A | B |",
        "|---|---|",
        "|  | longer |",
    };
    // Column A is widened to at least kMinColumnWidth (3) so the delimiter
    // cell still has room for its dashes ("---").
    const std::vector<std::string> expected = {
        "| A   | B      |",
        "| --- | ------ |",
        "|     | longer |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, EmptyCellsArePadded) {
    const std::vector<std::string> lines = {
        "| Column One | Column Two | Column Three |",
        "| --- | --- | --- |",
        "|  | middle |  |",
    };
    const std::vector<std::string> expected = {
        "| Column One | Column Two | Column Three |",
        "| ---------- | ---------- | ------------ |",
        "|            | middle     |              |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, CyrillicWidthCountsCodePointsNotBytes) {
    // Each Cyrillic letter is 2 UTF-8 bytes but 1 code point. Measuring bytes
    // would over-pad "Ян" (4 bytes) relative to "Алексей" (14 bytes) and would
    // misalign the pipes between rows and the delimiter.
    const std::vector<std::string> lines = {
        "| Имя | Возраст |",
        "| --- | --- |",
        "| Алексей | 30 |",
        "| Ян | 7 |",
    };
    const std::vector<std::string> expected = {
        "| Имя     | Возраст |",
        "| ------- | ------- |",
        "| Алексей | 30      |",
        "| Ян      | 7       |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, EmojiCountsAsOneCodePoint) {
    EXPECT_EQ(utf8Width("😀"), 1);
    EXPECT_EQ(utf8Width("a😀b"), 3);
    EXPECT_EQ(utf8Width("Привет"), 6);
    EXPECT_EQ(utf8Width(""), 0);
    const std::vector<std::string> lines = {
        "| Emoji | Text |",
        "| --- | --- |",
        "| 😀 | hi |",
    };
    // "Emoji" is 5 code points; "😀" is 1 code point (4 UTF-8 bytes), so the
    // emoji cell is padded with 4 spaces — not measured in bytes.
    const std::vector<std::string> expected = {
        "| Emoji | Text |",
        "| ----- | ---- |",
        "| 😀     | hi   |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, TableWithoutSeparatorIsNoOp) {
    const std::vector<std::string> lines = {
        "| a | b |",
        "| c | d |",
    };
    EXPECT_FALSE(parseTableBlock(lines).has_value());
    EXPECT_TRUE(formatLines(lines).empty());
    const std::string doc = "| a | b |\n| c | d |\n";
    EXPECT_FALSE(formatTableAtCursor(doc, 2).has_value());
}

TEST(TableFormat, SeparatorWithLettersIsNotDelimiter) {
    const std::vector<std::string> lines = {
        "| a | b |",
        "| x | y |",
        "| c | d |",
    };
    EXPECT_FALSE(parseTableBlock(lines).has_value());
}

TEST(TableFormat, EscapedPipeStaysInCell) {
    const std::vector<std::string> lines = {
        "| Expr | Value |",
        "| --- | --- |",
        "| a \\| b | 1 |",
    };
    const std::vector<std::string> expected = {
        "| Expr   | Value |",
        "| ------ | ----- |",
        "| a \\| b | 1     |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, DoubleBackslashBeforePipeIsADelimiter) {
    // "\\|" has an even backslash run, so the pipe is a real cell boundary.
    const std::vector<std::string> lines = {
        "| A | B |",
        "| --- | --- |",
        "| x \\\\| y |",
    };
    const std::optional<GfmTable> table = parseTableBlock(lines);
    ASSERT_TRUE(table.has_value());
    ASSERT_EQ(table->rows.size(), 1u);
    ASSERT_EQ(table->rows[0].size(), 2u);
    EXPECT_EQ(table->rows[0][0], "x \\\\");
    EXPECT_EQ(table->rows[0][1], "y");
}

TEST(TableFormat, PipeInsideBacktickCodeSpanIsNotACellBoundary) {
    // markdown-it's escapedSplit ignores '|' inside a `code span`; the
    // formatter must split the same way so preview and source agree.
    const std::vector<std::string> lines = {
        "| Expr | Value |",
        "| --- | --- |",
        "| `a|b` | 1 |",
    };
    const std::vector<std::string> expected = {
        "| Expr  | Value |",
        "| ----- | ----- |",
        "| `a|b` | 1     |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, CrlfAndLfProduceSameTableWithOriginalLineEndings) {
    const std::string lfDoc = "intro\n| a | b |\n| --- | --- |\n| c | d |\noutro\n";
    const std::string crlfDoc = "intro\r\n| a | b |\r\n| --- | --- |\r\n| c | d |\r\noutro\r\n";
    const std::size_t lfCursor = lfDoc.find("| a | b |") + 2;
    const std::size_t crlfCursor = crlfDoc.find("| a | b |") + 2;
    const auto lf = formatTableAtCursor(lfDoc, lfCursor);
    const auto crlf = formatTableAtCursor(crlfDoc, crlfCursor);
    ASSERT_TRUE(lf.has_value());
    ASSERT_TRUE(crlf.has_value());
    EXPECT_EQ(lf->replacement, "| a   | b   |\n| --- | --- |\n| c   | d   |");
    EXPECT_EQ(crlf->replacement, "| a   | b   |\r\n| --- | --- |\r\n| c   | d   |");
    // Only the table block is replaced: surrounding text and line endings stay.
    const auto lfResult = applyFormatCommand(lfDoc, lfCursor);
    const auto crlfResult = applyFormatCommand(crlfDoc, crlfCursor);
    ASSERT_TRUE(lfResult.has_value());
    ASSERT_TRUE(crlfResult.has_value());
    EXPECT_EQ(*lfResult, "intro\n| a   | b   |\n| --- | --- |\n| c   | d   |\noutro\n");
    EXPECT_EQ(*crlfResult,
              "intro\r\n| a   | b   |\r\n| --- | --- |\r\n| c   | d   |\r\noutro\r\n");
}

TEST(TableFormat, SingleColumn) {
    const std::vector<std::string> lines = {
        "| Header |",
        "| :--- |",
        "| long cell content |",
    };
    const std::vector<std::string> expected = {
        "| Header            |",
        "| :---------------- |",
        "| long cell content |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, RowsWithoutOuterPipesKeepStyle) {
    const std::vector<std::string> lines = {
        "Name | Age",
        "--- | ---",
        "Alice | 30",
        "Bob | 7",
    };
    const std::vector<std::string> expected = {
        "Name  | Age",
        "----- | ---",
        "Alice | 30",
        "Bob   | 7",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, LeadingOnlyPipeStyle) {
    const std::vector<std::string> lines = {
        "| A | B",
        "| --- | ---",
        "| c | d",
    };
    const std::vector<std::string> expected = {
        "| A   | B",
        "| --- | ---",
        "| c   | d",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, TrailingOnlyPipeStyle) {
    const std::vector<std::string> lines = {
        "A | B |",
        "--- | --- |",
        "c | d |",
    };
    const std::vector<std::string> expected = {
        "A   | B   |",
        "--- | --- |",
        "c   | d   |",
    };
    EXPECT_EQ(formatLines(lines), expected);
}

TEST(TableFormat, MissingCellsArePaddedAndExtraCellsKept) {
    const std::vector<std::string> lines = {
        "| A | B |",
        "| --- | --- | --- |",
        "| c |",
        "| d | e | f |",
    };
    const std::optional<GfmTable> table = parseTableBlock(lines);
    ASSERT_TRUE(table.has_value());
    const std::vector<std::string> formatted = formatTable(*table);
    ASSERT_EQ(formatted.size(), 4u);
    // Every formatted row has the same number of pipes/cells (3 columns).
    EXPECT_EQ(formatted[0], "| A   | B   |     |");
    EXPECT_EQ(formatted[1], "| --- | --- | --- |");
    EXPECT_EQ(formatted[2], "| c   |     |     |");
    EXPECT_EQ(formatted[3], "| d   | e   | f   |");
}

TEST(TableFormat, HeaderWithMoreCellsThanDelimiterIsRejected) {
    const std::vector<std::string> lines = {
        "| a | b | c |",
        "| --- | --- |",
        "| 1 | 2 |",
    };
    EXPECT_FALSE(parseTableBlock(lines).has_value());
}

TEST(TableFormat, FormattingIsIdempotent) {
    const std::vector<std::string> lines = {
        "| a | bb | ccc |",
        "| :-- | :-: | --: |",
        "| 1 | 22 | 333 |",
        "| 4444 | 5 | 66 |",
    };
    const std::vector<std::string> once = formatLines(lines);
    ASSERT_FALSE(once.empty());
    const std::vector<std::string> twice = formatLines(once);
    EXPECT_EQ(once, twice);
}

TEST(TableFormat, CursorOutsideTableIsNoOp) {
    const std::string doc =
        "paragraph\n\n| a | b |\n| --- | --- |\n| c | d |\n\nfooter\n";
    // Inside paragraph.
    EXPECT_FALSE(formatTableAtCursor(doc, 2).has_value());
    // Inside footer.
    EXPECT_FALSE(formatTableAtCursor(doc, doc.find("footer") + 1).has_value());
    // On a blank line after the table.
    EXPECT_FALSE(formatTableAtCursor(doc, doc.find("\n\nfooter") + 1).has_value());
    // Inside the table: header, delimiter, data row.
    EXPECT_TRUE(formatTableAtCursor(doc, doc.find("| a | b |") + 2).has_value());
    EXPECT_TRUE(formatTableAtCursor(doc, doc.find("| --- | --- |") + 2).has_value());
    EXPECT_TRUE(formatTableAtCursor(doc, doc.find("| c | d |") + 2).has_value());
}

TEST(TableFormat, CursorAtLineEndAndEmptyTableEdge) {
    // A cursor right before the line's EOL belongs to that line.
    const std::string doc = "| a | b |\n| --- | --- |\n| c | d |\n";
    const std::size_t headerEnd = 9; // just before '\n'
    const auto edit = formatTableAtCursor(doc, headerEnd);
    ASSERT_TRUE(edit.has_value());
    EXPECT_EQ(edit->startOffset, 0u);
    EXPECT_EQ(edit->endOffset, doc.find("| c | d |") + 9);
    EXPECT_EQ(edit->replacement, "| a   | b   |\n| --- | --- |\n| c   | d   |");
}

TEST(TableFormat, CursorMappingStaysInSameCell) {
    const std::string doc = "| Name | Age |\n| --- | --- |\n| Alice | 30 |\n";
    // Cursor inside "Alice" at its 3rd character.
    const std::size_t cursor = doc.find("Alice") + 2;
    const auto edit = formatTableAtCursor(doc, cursor);
    ASSERT_TRUE(edit.has_value());
    const std::string out = doc.substr(0, edit->startOffset) + edit->replacement +
                            doc.substr(edit->endOffset);
    const std::size_t mapped = edit->mappedCursorOffset;
    ASSERT_LT(mapped, out.size());
    EXPECT_EQ(out.substr(mapped, 3), "ice");
    // Cursor in the header "Name" stays in the header.
    const std::size_t headerCursor = doc.find("Name") + 1;
    const auto headerEdit = formatTableAtCursor(doc, headerCursor);
    ASSERT_TRUE(headerEdit.has_value());
    const std::string headerOut = doc.substr(0, headerEdit->startOffset) +
                                  headerEdit->replacement + doc.substr(headerEdit->endOffset);
    EXPECT_EQ(headerOut.substr(headerEdit->mappedCursorOffset, 1), "a");
}

TEST(TableFormat, TableBlockStopsAtNonPipeLine) {
    const std::string doc =
        "| a | b |\n| --- | --- |\n| c | d |\nnot a row\n| e | f |\n| --- | --- |\n| g | h |\n";
    const auto edit = formatTableAtCursor(doc, 2);
    ASSERT_TRUE(edit.has_value());
    EXPECT_EQ(edit->startOffset, 0u);
    EXPECT_EQ(edit->endOffset, doc.find("| c | d |") + 9);
    EXPECT_EQ(edit->replacement, "| a   | b   |\n| --- | --- |\n| c   | d   |");
}

} // namespace mn::edit
