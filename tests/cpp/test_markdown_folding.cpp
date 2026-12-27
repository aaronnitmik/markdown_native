// Unit tests for heading-based fold levels (backlog P1.2).
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "markdown/heading_folding.h"
#include "markdown/section_split.h"
#include "settings/settings_store.h"

namespace mn::markdown {
namespace {

int headerLevel(int level) {
    return (kFoldLevelBase + (level - 1)) | kFoldLevelHeaderFlag;
}

int bodyLevel(int level) {
    return kFoldLevelBase + level;
}

} // namespace

TEST(MarkdownFolding, EmptyDocument) {
    const std::vector<int> levels = computeFoldLevels("");
    ASSERT_EQ(levels.size(), 1u);
    EXPECT_EQ(levels[0], kFoldLevelBase);
}

TEST(MarkdownFolding, NoHeadings) {
    const std::vector<int> levels = computeFoldLevels("plain text\nsecond line\n");
    ASSERT_EQ(levels.size(), 3u);
    for (int level : levels) {
        EXPECT_EQ(level, kFoldLevelBase);
    }
}

TEST(MarkdownFolding, AtxLevelsOneToSix) {
    for (int n = 1; n <= 6; ++n) {
        const std::string heading(static_cast<size_t>(n), '#');
        const std::string doc = heading + " Title\nbody\n";
        const std::vector<int> levels = computeFoldLevels(doc);
        ASSERT_EQ(levels.size(), 3u);
        EXPECT_EQ(levels[0], headerLevel(n)) << "level " << n;
        EXPECT_EQ(levels[1], bodyLevel(n)) << "level " << n;
        EXPECT_EQ(levels[2], bodyLevel(n)) << "level " << n;
    }
}

TEST(MarkdownFolding, PreHeadingLinesStayAtBase) {
    const std::vector<int> levels = computeFoldLevels("intro\nstill intro\n# H1\nbody\n");
    ASSERT_EQ(levels.size(), 5u);
    EXPECT_EQ(levels[0], kFoldLevelBase);
    EXPECT_EQ(levels[1], kFoldLevelBase);
    EXPECT_EQ(levels[2], headerLevel(1));
    EXPECT_EQ(levels[3], bodyLevel(1));
    EXPECT_EQ(levels[4], bodyLevel(1)); // trailing newline starts another line
}

TEST(MarkdownFolding, NestedHeadings) {
    const std::string doc = "# A\na1\n## B\nb1\n### C\nc1\n## D\nd1\n# E\ne1\n";
    const std::vector<int> levels = computeFoldLevels(doc);
    ASSERT_EQ(levels.size(), 11u);
    EXPECT_EQ(levels[0], headerLevel(1));
    EXPECT_EQ(levels[1], bodyLevel(1));
    EXPECT_EQ(levels[2], headerLevel(2));
    EXPECT_EQ(levels[3], bodyLevel(2));
    EXPECT_EQ(levels[4], headerLevel(3));
    EXPECT_EQ(levels[5], bodyLevel(3));
    EXPECT_EQ(levels[6], headerLevel(2));
    EXPECT_EQ(levels[7], bodyLevel(2));
    EXPECT_EQ(levels[8], headerLevel(1));
    EXPECT_EQ(levels[9], bodyLevel(1));
    EXPECT_EQ(levels[10], bodyLevel(1));
}

TEST(MarkdownFolding, SetextHeadings) {
    // A setext heading starts on the text line; the underline is body text.
    const std::string doc = "Title\n=====\nbody\nSub\n---\nmore\n";
    const std::vector<int> levels = computeFoldLevels(doc);
    ASSERT_EQ(levels.size(), 7u);
    EXPECT_EQ(levels[0], headerLevel(1));
    EXPECT_EQ(levels[1], bodyLevel(1));
    EXPECT_EQ(levels[2], bodyLevel(1));
    EXPECT_EQ(levels[3], headerLevel(2));
    EXPECT_EQ(levels[4], bodyLevel(2));
    EXPECT_EQ(levels[5], bodyLevel(2));
    EXPECT_EQ(levels[6], bodyLevel(2));
}

TEST(MarkdownFolding, HeadingInsideBacktickFenceIsNotAFoldPoint) {
    const std::string doc = "# Real\n```\n# not a heading\n## also not\n```\ntail\n";
    const std::vector<int> levels = computeFoldLevels(doc);
    ASSERT_EQ(levels.size(), 7u);
    EXPECT_EQ(levels[0], headerLevel(1));
    for (size_t i = 1; i < levels.size(); ++i) {
        EXPECT_EQ(levels[i], bodyLevel(1)) << "line " << i;
        EXPECT_EQ(levels[i] & kFoldLevelHeaderFlag, 0) << "line " << i;
    }
}

TEST(MarkdownFolding, HeadingInsideTildeFenceIsNotAFoldPoint) {
    const std::string doc = "~~~\n# nope\n~~~\n# Real\nbody\n";
    const std::vector<int> levels = computeFoldLevels(doc);
    ASSERT_EQ(levels.size(), 6u);
    for (size_t i = 0; i < 3; ++i) {
        EXPECT_EQ(levels[i], kFoldLevelBase) << "line " << i;
    }
    EXPECT_EQ(levels[3], headerLevel(1));
    EXPECT_EQ(levels[4], bodyLevel(1));
    EXPECT_EQ(levels[5], bodyLevel(1));
}

TEST(MarkdownFolding, SetextInsideFenceIsNotAFoldPoint) {
    const std::vector<int> levels = computeFoldLevels("```\nTitle\n=====\n```\nbody\n");
    ASSERT_EQ(levels.size(), 6u);
    for (int level : levels) {
        EXPECT_EQ(level, kFoldLevelBase);
    }
}

TEST(MarkdownFolding, SetextUnderlineAfterBlankIsHorizontalRule) {
    const std::vector<int> levels = computeFoldLevels("para\n\n---\nbody\n");
    ASSERT_EQ(levels.size(), 5u);
    for (int level : levels) {
        EXPECT_EQ(level, kFoldLevelBase);
    }
}

TEST(MarkdownFolding, SevenHashesIsNotAHeading) {
    const std::vector<int> levels = computeFoldLevels("####### too deep\n#######\nbody\n");
    ASSERT_EQ(levels.size(), 4u);
    for (int level : levels) {
        EXPECT_EQ(level, kFoldLevelBase);
    }
}

TEST(MarkdownFolding, HashWithoutSpaceIsNotAHeading) {
    const std::vector<int> levels = computeFoldLevels("#tag\n##also\nbody\n");
    ASSERT_EQ(levels.size(), 4u);
    for (int level : levels) {
        EXPECT_EQ(level, kFoldLevelBase);
    }
}

TEST(MarkdownFolding, CrlfAtxHeadings) {
    const std::string doc = "# A\r\nbody\r\n## B\r\nmore\r\n";
    const std::vector<int> levels = computeFoldLevels(doc);
    ASSERT_EQ(levels.size(), 5u);
    EXPECT_EQ(levels[0], headerLevel(1));
    EXPECT_EQ(levels[1], bodyLevel(1));
    EXPECT_EQ(levels[2], headerLevel(2));
    EXPECT_EQ(levels[3], bodyLevel(2));
    EXPECT_EQ(levels[4], bodyLevel(2));
}

TEST(MarkdownFolding, CrlfSetextHeading) {
    const std::string doc = "Title\r\n=====\r\nbody\r\n";
    const std::vector<int> levels = computeFoldLevels(doc);
    ASSERT_EQ(levels.size(), 4u);
    EXPECT_EQ(levels[0], headerLevel(1));
    EXPECT_EQ(levels[1], bodyLevel(1));
    EXPECT_EQ(levels[2], bodyLevel(1));
    EXPECT_EQ(levels[3], bodyLevel(1));
}

TEST(MarkdownFolding, ConsecutiveHeadings) {
    const std::vector<int> levels = computeFoldLevels("# A\n## B\n### C\n");
    ASSERT_EQ(levels.size(), 4u);
    EXPECT_EQ(levels[0], headerLevel(1));
    EXPECT_EQ(levels[1], headerLevel(2));
    EXPECT_EQ(levels[2], headerLevel(3));
    EXPECT_EQ(levels[3], bodyLevel(3));
}

TEST(MarkdownFolding, HeadingAtEndOfDocumentWithoutNewline) {
    const std::vector<int> levels = computeFoldLevels("# only heading");
    ASSERT_EQ(levels.size(), 1u);
    EXPECT_EQ(levels[0], headerLevel(1));
}

TEST(MarkdownFolding, HeaderFlagOnlyOnHeadingLines) {
    const std::string doc = "pre\n# A\ntext\n## B\ntext\n```\n# fake\n```\n";
    const std::vector<int> expected = {
        kFoldLevelBase, headerLevel(1), bodyLevel(1), headerLevel(2), bodyLevel(2),
        bodyLevel(2),   bodyLevel(2),   bodyLevel(2), bodyLevel(2),
    };
    EXPECT_EQ(computeFoldLevels(doc), expected);
}

TEST(MarkdownFolding, MatchesSectionSplitLineCount) {
    const char* docs[] = {"", "\n", "# A\nbody", "a\r\nb\r\n", "x\n\ny\n", "# h"};
    for (const char* doc : docs) {
        EXPECT_EQ(computeFoldLevels(doc).size(), static_cast<size_t>(countLines(doc)))
            << "document: " << doc;
    }
}

TEST(MarkdownFolding, HeadingLevelsFollowEveryHeadingInOrder) {
    // Each heading's number matches by how many enclosing lower-numbered
    // headings are open at that line (the Scintilla GetLastChild contract).
    const std::string doc = "## deep first\nbody\n# top\nbody\n## mid\nbody\n";
    const std::vector<int> levels = computeFoldLevels(doc);
    ASSERT_EQ(levels.size(), 7u);
    EXPECT_EQ(levels[0], headerLevel(2));
    EXPECT_EQ(levels[1], bodyLevel(2));
    EXPECT_EQ(levels[2], headerLevel(1));
    EXPECT_EQ(levels[3], bodyLevel(1));
    EXPECT_EQ(levels[4], headerLevel(2));
    EXPECT_EQ(levels[5], bodyLevel(2));
    EXPECT_EQ(levels[6], bodyLevel(2));
}

} // namespace mn::markdown

namespace mn::settings {

TEST(HeadingFolding, SettingDefaultsToOn) {
    // Backlog P1.2: heading folding is on by default; the menu toggle flips it
    // and persists HeadingFolding=0/1 in the INI.
    const Settings defaults{};
    EXPECT_TRUE(defaults.headingFoldingEnabled);
}

} // namespace mn::settings
