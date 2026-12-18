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
    EXPECT_EQ(styleAt(runs, static_cast<int>(tick)), kStyleCode);
    EXPECT_EQ(styleAt(runs, static_cast<int>(text)), kStyleCode);
    // After the closing backtick: default.
    const size_t after = doc.find("here");
    EXPECT_EQ(styleAt(runs, static_cast<int>(after)), kStyleDefault);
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
