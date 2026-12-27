// Unit tests for standalone HTML export helpers (backlog P1.4).
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

#include "render/export_html.h"

namespace mn::render {

TEST(ExportHtml, DefaultNameReplacesExtension) {
    EXPECT_EQ(defaultExportName(L"C:\\docs\\note.md"), L"C:\\docs\\note.html");
    EXPECT_EQ(defaultExportName(L"C:\\docs\\note.markdown"), L"C:\\docs\\note.html");
    EXPECT_EQ(defaultExportName(L"C:\\docs\\a.b.md"), L"C:\\docs\\a.b.html");
    EXPECT_EQ(defaultExportName(L"C:\\docs\\readme"), L"C:\\docs\\readme.html");
}

TEST(ExportHtml, DefaultNameKeepsDirectoryDotsAndCyrillic) {
    EXPECT_EQ(defaultExportName(L"C:\\my.docs\\Итоги\\Мой файл.md"),
              L"C:\\my.docs\\Итоги\\Мой файл.html");
    EXPECT_EQ(defaultExportName(L"D:/work/отчёт"), L"D:/work/отчёт.html");
}

TEST(ExportHtml, DefaultNameUntitledFallback) {
    EXPECT_EQ(defaultExportName(L""), L"Untitled.html");
    EXPECT_EQ(defaultExportName(L"C:\\docs\\"), L"Untitled.html");
}

TEST(ExportHtml, RequestExportMessageShape) {
    EXPECT_EQ(buildRequestExportJson(), "{\"type\":\"requestExport\",\"v\":1}");
}

TEST(ExportHtml, ParseValidMessageWithQuotesNewlinesAndCyrillic) {
    // The HTML payload is a JSON-escaped string: quotes, newlines, tabs and
    // non-ASCII text must survive the round trip.
    const std::string json =
        "{\"type\":\"exportHtml\",\"v\":1,\"html\":"
        "\"<!DOCTYPE html>\\n<title>\\\"\\u041f\\u0440\\u0438\\u0432\\u0435\\u0442\\\"</title>\\n\"}";
    std::string html;
    ASSERT_TRUE(parseExportHtmlMessage(json, html));
    EXPECT_EQ(html,
              "<!DOCTYPE html>\n<title>\"\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82\"</title>\n");
}

TEST(ExportHtml, ParseHandlesEscapesAndSurrogatePairs) {
    // \uD83D\uDE00 is U+1F600 (emoji), encoded as a 4-byte UTF-8 sequence.
    const std::string json =
        "{\"type\":\"exportHtml\",\"v\":1,\"html\":\"a\\\\b\\\"c\\td\\uD83D\\uDE00\"}";
    std::string html;
    ASSERT_TRUE(parseExportHtmlMessage(json, html));
    EXPECT_EQ(html, "a\\b\"c\td\xF0\x9F\x98\x80");
}

TEST(ExportHtml, ParseIgnoresUnknownKeys) {
    const std::string json =
        "{\"type\":\"exportHtml\",\"v\":1,\"title\":\"ignored\",\"n\":7,"
        "\"html\":\"<p>x</p>\"}";
    std::string html;
    ASSERT_TRUE(parseExportHtmlMessage(json, html));
    EXPECT_EQ(html, "<p>x</p>");
}

TEST(ExportHtml, ParseRejectsWrongTypeVersionOrMissingHtml) {
    std::string html;
    EXPECT_FALSE(parseExportHtmlMessage(
        "{\"type\":\"sectionsChanged\",\"v\":1,\"html\":\"x\"}", html));
    EXPECT_FALSE(parseExportHtmlMessage(
        "{\"type\":\"exportHtml\",\"v\":2,\"html\":\"x\"}", html));
    EXPECT_FALSE(parseExportHtmlMessage(
        "{\"type\":\"exportHtml\",\"v\":1}", html));
    EXPECT_FALSE(parseExportHtmlMessage("not json", html));
    EXPECT_FALSE(parseExportHtmlMessage("", html));
}

TEST(ExportHtml, WriteFileIsUtf8WithoutBom) {
    // Writes to a temp file under the test working directory.
    const std::wstring path = L"mdn_export_test.html";
    const std::string html = "<!DOCTYPE html>\n<p>\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82</p>\n";
    ASSERT_TRUE(writeExportFile(path, html));
    EXPECT_TRUE(writeExportFile(path, html)); // truncates on rewrite

    std::string readBack;
    {
        std::ifstream in(std::filesystem::path(path), std::ios::binary);
        ASSERT_TRUE(in.good());
        readBack.assign(std::istreambuf_iterator<char>(in),
                        std::istreambuf_iterator<char>());
    }
    ASSERT_EQ(readBack.size(), html.size());
    EXPECT_EQ(readBack, html);
    // No UTF-8 BOM.
    EXPECT_NE(readBack.rfind("\xEF\xBB\xBF", 0), 0u);
    std::error_code ec;
    std::filesystem::remove(std::filesystem::path(path), ec);
}

} // namespace mn::render
