// MarkdownNative — unit tests for the markdown source styler (M5, ADR-0002).
#include "highlight/markdown_styler.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace mn::highlight {
namespace {

// Returns the style at a byte position by walking the runs.
int styleAt(const std::vector<StyleRun>& runs, int pos) {
    for (const StyleRun& r : runs) {
        if (pos >= r.start && pos < r.start + r.length) {
            return r.style;
        }
    }
    return kStyleDefault;
}

// Runs must cover [0, size) with no gaps/overlaps (styleMarkdown contract).
void expectRunsCover(const std::vector<StyleRun>& runs, int size) {
    int pos = 0;
    for (const StyleRun& r : runs) {
        ASSERT_EQ(r.start, pos);
        pos = r.start + r.length;
        ASSERT_GT(r.length, 0);
    }
    EXPECT_EQ(pos, size);
}

TEST(MarkdownStyler, HeadingMarkersAndText) {
    const std::string doc = "# Hello\n";
    const auto runs = styleMarkdown(doc);
    expectRunsCover(runs, static_cast<int>(doc.size()));
    EXPECT_EQ(styleAt(runs, 0), kStyleMarker);   // '#'
    EXPECT_EQ(styleAt(runs, 2), kStyleHeading);  // 'H'
    // '\n' falls into the heading run (no separate EOL style) — fine.
}

TEST(MarkdownStyler, HeadingLevelsDoNotLeak) {
    const std::string doc = "###### deep\n";
    const auto runs = styleMarkdown(doc);
    EXPECT_EQ(styleAt(runs, 0), kStyleMarker);
    EXPECT_EQ(styleAt(runs, 7), kStyleHeading);
}

TEST(MarkdownStyler, NotAHeadingWhenHashInsideText) {
    const std::string doc = "plain # text\n";
    const auto runs = styleMarkdown(doc);
    // '#' at position 6 is not a heading marker (line doesn't start with #).
    EXPECT_EQ(styleAt(runs, 6), kStyleDefault);
}

TEST(MarkdownStyler, FenceContentIsCode) {
    const std::string doc = "```js\nconst x = 1;\n```\n";
    const auto runs = styleMarkdown(doc);
    // Fence marker line.
    EXPECT_EQ(styleAt(runs, 0), kStyleMarker);
    // Content inside the fence.
    const size_t contentStart = doc.find("const");
    EXPECT_EQ(styleAt(runs, static_cast<int>(contentStart)), kStyleCode);
    // Closing fence marker.
    const size_t close = doc.find("```", contentStart);
    EXPECT_EQ(styleAt(runs, static_cast<int>(close)), kStyleMarker);
}

TEST(MarkdownStyler, TildeFence) {
    const std::string doc = "~~~\ncode\n~~~\n";
    const auto runs = styleMarkdown(doc);
    const size_t content = doc.find("code");
    EXPECT_EQ(styleAt(runs, static_cast<int>(content)), kStyleCode);
}

TEST(MarkdownStyler, HeadingInsideFenceIsCodeNotHeading) {
    const std::string doc = "```\n# not a heading\n```\n";
    const auto runs = styleMarkdown(doc);
    const size_t hash = doc.find('#');
    EXPECT_EQ(styleAt(runs, static_cast<int>(hash)), kStyleCode);
}

TEST(MarkdownStyler, InlineCode) {
    const std::string doc = "use `SCI_GETTEXT` here\n";
    const auto runs = styleMarkdown(doc);
    const size_t tick = doc.find('`');
    const size_t text = doc.find("SCI");
    // MDN: inline code has its own slot (mono, no background), distinct from
    // fenced block code (kStyleCode).
    EXPECT_EQ(styleAt(runs, static_cast<int>(tick)), kStyleCodeInline);
    EXPECT_EQ(styleAt(runs, static_cast<int>(text)), kStyleCodeInline);
    // After the closing backtick: default.
    const size_t after = doc.find("here");
    EXPECT_EQ(styleAt(runs, static_cast<int>(after)), kStyleDefault);
}

TEST(MarkdownStyler, InlineCodeDiffersFromBlockCode) {
    const std::string doc = "`inline`\n\n```cpp\nblock\n```\n";
    const auto runs = styleMarkdown(doc);
    const size_t inlineText = doc.find("inline");
    const size_t blockText = doc.find("block");
    EXPECT_EQ(styleAt(runs, static_cast<int>(inlineText)), kStyleCodeInline);
    EXPECT_EQ(styleAt(runs, static_cast<int>(blockText)), kStyleCode);
    EXPECT_NE(kStyleCodeInline, kStyleCode);
}

TEST(MarkdownStyler, StrikethroughPaired) {
    const std::string doc = "a ~~old~~ b\n";
    const auto runs = styleMarkdown(doc);
    expectRunsCover(runs, static_cast<int>(doc.size()));
    const size_t open = doc.find("~~");
    const size_t text = doc.find("old");
    const size_t close = doc.find("~~", open + 2);
    EXPECT_EQ(styleAt(runs, static_cast<int>(open)), kStyleMarker);
    EXPECT_EQ(styleAt(runs, static_cast<int>(open) + 1), kStyleMarker);
    EXPECT_EQ(styleAt(runs, static_cast<int>(text)), kStyleStrikethrough);
    EXPECT_EQ(styleAt(runs, static_cast<int>(close)), kStyleMarker);
    EXPECT_EQ(styleAt(runs, static_cast<int>(doc.find('b'))), kStyleDefault);
}

TEST(MarkdownStyler, StrikethroughUnpairedIsDefault) {
    const std::string doc = "a ~~old b\n";
    const auto runs = styleMarkdown(doc);
    expectRunsCover(runs, static_cast<int>(doc.size()));
    const size_t mark = doc.find("~~");
    const size_t text = doc.find("old");
    EXPECT_EQ(styleAt(runs, static_cast<int>(mark)), kStyleDefault);
    EXPECT_EQ(styleAt(runs, static_cast<int>(text)), kStyleDefault);
}

TEST(MarkdownStyler, SingleTildeIsDefault) {
    const std::string doc = "a ~ b\n";
    const auto runs = styleMarkdown(doc);
    EXPECT_EQ(styleAt(runs, static_cast<int>(doc.find('~'))), kStyleDefault);
}

TEST(MarkdownStyler, FenceInfoString) {
    const std::string doc = "```js\nconst x = 1;\n```\n";
    const auto runs = styleMarkdown(doc);
    expectRunsCover(runs, static_cast<int>(doc.size()));
    EXPECT_EQ(styleAt(runs, 0), kStyleMarker);            // '`'
    EXPECT_EQ(styleAt(runs, 2), kStyleMarker);            // third '`'
    EXPECT_EQ(styleAt(runs, 3), kStyleFenceInfo);         // 'j'
    EXPECT_EQ(styleAt(runs, 4), kStyleFenceInfo);         // 's'
    const size_t content = doc.find("const");
    EXPECT_EQ(styleAt(runs, static_cast<int>(content)), kStyleCode);
    // Closing fence stays marker-styled.
    const size_t close = doc.find("```", content);
    EXPECT_EQ(styleAt(runs, static_cast<int>(close)), kStyleMarker);
}

TEST(MarkdownStyler, FenceInfoStringSkipsSpaces) {
    const std::string doc = "```  cpp\nint x;\n```\n";
    const auto runs = styleMarkdown(doc);
    // Spaces between the marker and the language stay marker-styled.
    EXPECT_EQ(styleAt(runs, 3), kStyleMarker);
    EXPECT_EQ(styleAt(runs, 4), kStyleMarker);
    EXPECT_EQ(styleAt(runs, 5), kStyleFenceInfo);
    EXPECT_EQ(styleAt(runs, 7), kStyleFenceInfo);
    const size_t content = doc.find("int");
    EXPECT_EQ(styleAt(runs, static_cast<int>(content)), kStyleCode);
}

TEST(MarkdownStyler, FenceWithoutInfoStringHasNoInfoRun) {
    const std::string doc = "```\ncode\n```\n";
    const auto runs = styleMarkdown(doc);
    const size_t content = doc.find("code");
    EXPECT_EQ(styleAt(runs, static_cast<int>(content)), kStyleCode);
    // No byte on the opening line is info-styled.
    for (const StyleRun& r : runs) {
        if (r.start < 3) {
            EXPECT_NE(r.style, kStyleFenceInfo);
        }
    }
}

TEST(MarkdownStyler, TableHeaderSeparatorAndData) {
    const std::string doc = "| A | B |\n|---|---|\n| 1 | 2 |\n";
    const auto runs = styleMarkdown(doc);
    expectRunsCover(runs, static_cast<int>(doc.size()));
    const size_t header = doc.find("A");
    const size_t headerPipe = doc.find('|');
    const size_t sep = doc.find("|---|");
    const size_t data = doc.find('1');
    EXPECT_EQ(styleAt(runs, static_cast<int>(headerPipe)), kStyleStrong);
    EXPECT_EQ(styleAt(runs, static_cast<int>(header)), kStyleStrong);
    EXPECT_EQ(styleAt(runs, static_cast<int>(sep)), kStyleMarker);
    EXPECT_EQ(styleAt(runs, static_cast<int>(data)), kStyleDefault);
}

TEST(MarkdownStyler, TableHeaderSuppressesInlineMarkup) {
    const std::string doc = "| **Bold** | `code` |\n|---|---|\n| x | y |\n";
    const auto runs = styleMarkdown(doc);
    const size_t bold = doc.find("Bold");
    const size_t code = doc.find("code");
    // Header row is bold-styled as a whole, not inline strong/code.
    EXPECT_EQ(styleAt(runs, static_cast<int>(bold)), kStyleStrong);
    EXPECT_EQ(styleAt(runs, static_cast<int>(code)), kStyleStrong);
    // Data row still runs inline markup normally.
    const size_t x = doc.find('x');
    EXPECT_EQ(styleAt(runs, static_cast<int>(x)), kStyleDefault);
}

TEST(MarkdownStyler, TableWithoutOuterPipes) {
    const std::string doc = "A | B\n---|---\n1 | 2\n";
    const auto runs = styleMarkdown(doc);
    const size_t header = doc.find('A');
    const size_t sep = doc.find("---");
    const size_t data = doc.find('1');
    EXPECT_EQ(styleAt(runs, static_cast<int>(header)), kStyleStrong);
    EXPECT_EQ(styleAt(runs, static_cast<int>(sep)), kStyleMarker);
    EXPECT_EQ(styleAt(runs, static_cast<int>(data)), kStyleDefault);
}

TEST(MarkdownStyler, PipeLineWithoutDelimiterIsNotTable) {
    const std::string doc = "a | b\nplain text\n";
    const auto runs = styleMarkdown(doc);
    EXPECT_EQ(styleAt(runs, static_cast<int>(doc.find('a'))), kStyleDefault);
    EXPECT_EQ(styleAt(runs, static_cast<int>(doc.find('|'))), kStyleDefault);
    EXPECT_EQ(styleAt(runs, static_cast<int>(doc.find("plain"))), kStyleDefault);
}

TEST(MarkdownStyler, AutolinkHttpAndHttps) {
    const std::string doc = "see http://example.com/a then https://two.test/b?q=1 end\n";
    const auto runs = styleMarkdown(doc);
    expectRunsCover(runs, static_cast<int>(doc.size()));
    const size_t http = doc.find("http://");
    const size_t httpEnd = doc.find(' ', http);
    EXPECT_EQ(styleAt(runs, static_cast<int>(http)), kStyleLink);
    EXPECT_EQ(styleAt(runs, static_cast<int>(httpEnd - 1)), kStyleLink);
    EXPECT_EQ(styleAt(runs, static_cast<int>(httpEnd + 1)), kStyleDefault); // 't' of then
    const size_t https = doc.find("https://");
    const size_t httpsEnd = doc.find(' ', https);
    EXPECT_EQ(styleAt(runs, static_cast<int>(https)), kStyleLink);
    EXPECT_EQ(styleAt(runs, static_cast<int>(httpsEnd - 1)), kStyleLink);
    EXPECT_EQ(styleAt(runs, static_cast<int>(doc.find("end"))), kStyleDefault);
}

TEST(MarkdownStyler, AutolinkStopsAtAngleBracket) {
    const std::string doc = "go http://x.test<tag> now\n";
    const auto runs = styleMarkdown(doc);
    const size_t lt = doc.find('<');
    EXPECT_EQ(styleAt(runs, static_cast<int>(lt - 1)), kStyleLink);
    EXPECT_EQ(styleAt(runs, static_cast<int>(lt)), kStyleDefault);
}

TEST(MarkdownStyler, NoProtocolIsNotAutolink) {
    const std::string doc = "www.example.com and example.com and ftp://x\n";
    const auto runs = styleMarkdown(doc);
    EXPECT_EQ(styleAt(runs, static_cast<int>(doc.find("www"))), kStyleDefault);
    EXPECT_EQ(styleAt(runs, static_cast<int>(doc.find("example.com"))), kStyleDefault);
    EXPECT_EQ(styleAt(runs, static_cast<int>(doc.find("ftp"))), kStyleDefault);
}

TEST(MarkdownStyler, StrongAndEmphasis) {
    const std::string doc = "a **bold** b\n";
    const auto runs = styleMarkdown(doc);
    const size_t marker = doc.find("**");
    const size_t text = doc.find("bold");
    EXPECT_EQ(styleAt(runs, static_cast<int>(marker)), kStyleMarker);
    EXPECT_EQ(styleAt(runs, static_cast<int>(text)), kStyleStrong);
}

TEST(MarkdownStyler, EmphasisSingleStar) {
    const std::string doc = "a *ital* b\n";
    const auto runs = styleMarkdown(doc);
    const size_t text = doc.find("ital");
    EXPECT_EQ(styleAt(runs, static_cast<int>(text)), kStyleEmphasis);
}

TEST(MarkdownStyler, UnclosedMarkerIsDefault) {
    const std::string doc = "a ** bold b\n";
    const auto runs = styleMarkdown(doc);
    // No closing ** — nothing is styled as strong; markers stay plain too.
    const size_t stars = doc.find("**");
    EXPECT_EQ(styleAt(runs, static_cast<int>(stars)), kStyleDefault);
}

TEST(MarkdownStyler, QuoteLine) {
    const std::string doc = "> quoted text\n";
    const auto runs = styleMarkdown(doc);
    EXPECT_EQ(styleAt(runs, 0), kStyleMarker);  // '>' + space
    EXPECT_EQ(styleAt(runs, 2), kStyleQuote);
}

TEST(MarkdownStyler, UnorderedListMarker) {
    const std::string doc = "- item\n";
    const auto runs = styleMarkdown(doc);
    EXPECT_EQ(styleAt(runs, 0), kStyleMarker);  // "- "
    EXPECT_EQ(styleAt(runs, 2), kStyleDefault); // item text
}

TEST(MarkdownStyler, OrderedListMarker) {
    const std::string doc = "1. first\n";
    const auto runs = styleMarkdown(doc);
    EXPECT_EQ(styleAt(runs, 0), kStyleMarker);  // "1. "
    EXPECT_EQ(styleAt(runs, 3), kStyleDefault);
}

TEST(MarkdownStyler, TaskListMarker) {
    const std::string doc = "- [x] done\n";
    const auto runs = styleMarkdown(doc);
    EXPECT_EQ(styleAt(runs, 0), kStyleMarker); // "- "
    // [x] is a link-like bracket span: styled as link (matches the checkbox look).
    const size_t bracket = doc.find('[');
    EXPECT_EQ(styleAt(runs, static_cast<int>(bracket)), kStyleLink);
}

TEST(MarkdownStyler, Link) {
    const std::string doc = "see [docs](http://x) now\n";
    const auto runs = styleMarkdown(doc);
    const size_t label = doc.find("docs");
    const size_t url = doc.find("http");
    EXPECT_EQ(styleAt(runs, static_cast<int>(label)), kStyleLink);
    EXPECT_EQ(styleAt(runs, static_cast<int>(url)), kStyleMarker);
}

TEST(MarkdownStyler, SetextUnderline) {
    const std::string doc = "Title\n=====\ntext\n";
    const auto runs = styleMarkdown(doc);
    const size_t eq = doc.find("=====");
    EXPECT_EQ(styleAt(runs, static_cast<int>(eq)), kStyleMarker);
}

TEST(MarkdownStyler, EmptyDocument) {
    const auto runs = styleMarkdown("");
    EXPECT_TRUE(runs.empty());
}

TEST(MarkdownStyler, RunsAreSortedAndCoalesced) {
    const std::string doc = "# T\n\nsome `code` and **b**\n";
    const auto runs = styleMarkdown(doc);
    int lastEnd = -1;
    int lastStyle = -1;
    for (const StyleRun& r : runs) {
        EXPECT_GT(r.start, lastEnd - 1); // strictly non-overlapping
        // No two adjacent runs share a style (coalescing contract).
        EXPECT_NE(r.style, lastStyle);
        lastEnd = r.start + r.length;
        lastStyle = r.style;
    }
}

} // namespace
} // namespace mn::highlight
