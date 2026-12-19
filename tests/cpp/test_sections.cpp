// Unit tests for the section splitter (StackEdit-style sections).
#include <gtest/gtest.h>

#include <string>

#include "markdown/section_split.h"

namespace mn::markdown {

TEST(Sections, PlainTextSingleSection) {
    const auto sections = splitSections("just some text\nmore text\n");
    ASSERT_EQ(sections.size(), 1u);
    EXPECT_EQ(sections[0].startOffset, 0);
    EXPECT_EQ(sections[0].startLine, 0);
}

TEST(Sections, AtxHeadingStartsSection) {
    const std::string doc = "intro\n# First\nbody one\n## Second\nbody two\n";
    const auto sections = splitSections(doc);
    ASSERT_EQ(sections.size(), 3u);
    EXPECT_EQ(sections[0].startOffset, 0);
    EXPECT_EQ(sections[1].startLine, 1);
    EXPECT_EQ(sections[2].startLine, 3);
    EXPECT_EQ(sections[2].startOffset, doc.find("## Second"));
}

TEST(Sections, HeadingInsideFenceIsIgnored) {
    const std::string doc = "# Real\n```text\n# not a heading\n```\ntail\n";
    const auto sections = splitSections(doc);
    // Only "# Real" starts a section; the fenced "# not a heading" must NOT.
    ASSERT_EQ(sections.size(), 1u);
    EXPECT_EQ(sections[0].startOffset, doc.find("# Real"));
}

// MDN: regression — CRLF documents used to collapse into ONE section: the
// trailing '\r' made "```\r" never close a fence (and "\r" never blank),
// so everything after the first fence was swallowed as fence content.
TEST(Sections, CrlfFenceClosesAndHeadingsStillSplit) {
    const std::string doc =
        "## A\r\n\r\ntext\r\n\r\n```\r\ncode\r\n```\r\n\r\n## B\r\n\r\nmore\r\n";
    const auto sections = splitSections(doc);
    ASSERT_EQ(sections.size(), 2u);
    EXPECT_EQ(sections[0].startOffset, 0);
    EXPECT_EQ(sections[1].startOffset, doc.find("## B"));
}

TEST(Sections, CrlfSetextAndBlankLines) {
    // "\r"-only lines must count as blank so setext underlines work on CRLF.
    const std::string doc = "para\r\nTitle\r\n=====\r\nbody\r\n";
    const auto sections = splitSections(doc);
    ASSERT_EQ(sections.size(), 2u);
    EXPECT_EQ(sections[1].startOffset, doc.find("Title"));
}

TEST(Sections, TildeFence) {
    const std::string doc = "~~~\n# nope\n~~~\nafter\n";
    const auto sections = splitSections(doc);
    ASSERT_EQ(sections.size(), 1u);
}

TEST(Sections, SetextUnderlineStartsSectionOnPreviousLine) {
    const std::string doc = "para\nTitle\n=====\nbody\n";
    const auto sections = splitSections(doc);
    // "para" is the leading section, then the setext heading at "Title".
    ASSERT_EQ(sections.size(), 2u);
    EXPECT_EQ(sections[1].startOffset, doc.find("Title"));
    EXPECT_EQ(sections[1].startLine, 1);
}

TEST(Sections, SetextUnderlineAfterBlankIsHr) {
    // A "---" after a blank line is an <hr>, not a heading underline.
    const std::string doc = "para\n\n---\nbody\n";
    const auto sections = splitSections(doc);
    EXPECT_EQ(sections.size(), 1u);
}

TEST(Sections, EmptyDocument) {
    EXPECT_TRUE(splitSections("").empty());
}

TEST(Sections, DocumentEndingWithHeading) {
    const std::string doc = "# head only";
    const auto sections = splitSections(doc);
    ASSERT_EQ(sections.size(), 1u);
    EXPECT_EQ(sections[0].startOffset, 0);
    EXPECT_EQ(sections[0].endOffset, doc.size());
}

} // namespace mn::markdown
