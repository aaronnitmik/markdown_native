// Unit tests for mn::utils string helpers.
#include <gtest/gtest.h>

#include "utils/str.h"

namespace mn::utils {

TEST(Str, Utf8RoundTrip) {
    const std::string src = "hello \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 -- 42";
    const auto wide = utf8ToWide(src);
    ASSERT_FALSE(wide.empty());
    const auto back = wideToUtf8(wide);
    EXPECT_EQ(back, src);
}

TEST(Str, EmptyConversions) {
    EXPECT_TRUE(utf8ToWide("").empty());
    EXPECT_TRUE(wideToUtf8(L"").empty());
}

TEST(Str, InvalidUtf8FallsBackLenient) {
    // Lone continuation byte: strict conversion fails, lenient yields something.
    const auto wide = utf8ToWide(std::string_view("\x80\x80", 2));
    EXPECT_FALSE(wide.empty()); // replacement chars, not a crash
}

TEST(Str, EndsWithAsciiCaseInsensitive) {
    EXPECT_TRUE(endsWithAscii("readme.MD", ".md"));
    EXPECT_TRUE(endsWithAscii("notes.markdown", ".Markdown"));
    EXPECT_FALSE(endsWithAscii("notes.mdx", ".md"));
    EXPECT_FALSE(endsWithAscii(".md", ".markdown"));
}

TEST(Str, StartsWithAscii) {
    EXPECT_TRUE(startsWithAscii("#Title", "#"));
    EXPECT_FALSE(startsWithAscii("Title", "##"));
}

TEST(Str, ToLowerAscii) {
    EXPECT_EQ(toLowerAscii("HeLLo"), "hello");
    // Cyrillic stays untouched (ASCII-only lowering).
    EXPECT_EQ(toLowerAscii("\xD0\x90"), "\xD0\x90");
}

} // namespace mn::utils
