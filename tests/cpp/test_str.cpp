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

TEST(Str, IsValidUtf8Gate) {
    // MDN: Fix 5 (review-flash-6 blocker) — the preview pipeline gates on
    // strict validity: invalid bytes in a UTF-8-codepage buffer must be
    // refused (U+FFFD replacement drifts every protocol offset).
    EXPECT_TRUE(isValidUtf8(""));
    EXPECT_TRUE(isValidUtf8("plain ascii"));
    EXPECT_TRUE(isValidUtf8("\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82"));
    EXPECT_TRUE(isValidUtf8("# H\n\n- [ ] [ ] x\n"));
    EXPECT_FALSE(isValidUtf8(std::string_view("\xFF", 1)));
    EXPECT_FALSE(isValidUtf8("# H\n\n\xFF\xFF\n- [ ] [ ] x\n")); // review probe
    EXPECT_FALSE(isValidUtf8(std::string("abc") + '\xC3')); // truncated seq
    EXPECT_FALSE(isValidUtf8(std::string_view("\xE0\x80\x80", 3))); // overlong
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

TEST(Str, CodePageToUtf8ConvertsCyrillicFromACP1251) {
    // "Привет" in Windows-1251 bytes.
    const std::string_view cp1251("\xCF\xF0\xE8\xE2\xE5\xF2", 6);
    std::string out;
    ASSERT_TRUE(codePageToUtf8(cp1251, 1251, out));
    EXPECT_EQ(out, "Привет");
}

TEST(Str, CodePageToUtf8EmptyInput) {
    std::string out = "stale";
    ASSERT_TRUE(codePageToUtf8("", 1251, out));
    EXPECT_EQ(out, "");
}

TEST(Str, CodePageToUtf8InvalidCodePageFails) {
    std::string out;
    EXPECT_FALSE(codePageToUtf8("text", 0xFFFFFF, out));
}

TEST(Str, CodePageToUtf8Utf8Passthrough) {
    // 65001 is CP_UTF8; spelled as a literal because str.h no longer pulls in
    // <windows.h> (the Win32 headers stay in str.cpp only).
    std::string out;
    ASSERT_TRUE(codePageToUtf8("plain ascii", 65001, out));
    EXPECT_EQ(out, "plain ascii");
}

TEST(Str, CodePageToUtf8PassthroughKeepsNonAsciiAndNul) {
    // MDN: review follow-up — the CP_UTF8 path is an UNCHECKED pass-through:
    // it must preserve every byte verbatim (valid Cyrillic UTF-8, an invalid
    // 0x80 0x80 sequence). Validity checks belong to the caller
    // (paste_command.cpp gates with isValidUtf8 on that path).
    // NOTE: std::string literals cannot carry an embedded NUL past the
    // terminator — the NUL-preservation case needs an explicit length.
    const std::string bytes = "a\xD0\x90\x80\x80z\x00z";
    // "a" + 2-byte UTF-8 + 2 invalid bytes + "z" = 6; the \x00z tail is cut.
    ASSERT_EQ(bytes.size(), 6); // the literal cuts at the NUL — see NOTE above.
    std::string out;
    ASSERT_TRUE(codePageToUtf8(bytes, 65001, out));
    EXPECT_EQ(out, bytes);

    // Explicit-length input: an embedded NUL in the middle is preserved.
    const char raw[] = {'a', '\x00', 'z'};
    const std::string_view withNul(raw, 3);
    std::string out2;
    ASSERT_TRUE(codePageToUtf8(withNul, 65001, out2));
    EXPECT_EQ(out2.size(), 3);
    EXPECT_EQ(out2[0], 'a');
    EXPECT_EQ(out2[1], '\x00');
    EXPECT_EQ(out2[2], 'z');
}

} // namespace mn::utils
