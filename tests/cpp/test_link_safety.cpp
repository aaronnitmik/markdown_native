// Unit tests for the link-safety policy (backlog P1.10):
//  - mn::utils::isSafeExternalUrl — strict http/https allowlist for ShellExecuteW;
//  - mn::utils::isInternalPreviewUri / isInternalPreviewResource — the
//    WebView2 navigation/resource lock to the internal preview document;
//  - mn::render::parseLinkClickMessage — the JS->C++ linkClick protocol frame.
#include <gtest/gtest.h>

#include <string>

#include "render/link_click.h"
#include "utils/url_safety.h"

namespace mn {

// ---------------------------------------------------------------------------
// isSafeExternalUrl
// ---------------------------------------------------------------------------

TEST(LinkSafety, AcceptsHttpAndHttps) {
    EXPECT_TRUE(utils::isSafeExternalUrl("http://example.com"));
    EXPECT_TRUE(utils::isSafeExternalUrl("https://example.com"));
    EXPECT_TRUE(utils::isSafeExternalUrl("https://example.com/path?q=1#frag"));
    EXPECT_TRUE(utils::isSafeExternalUrl("http://example.com:8080/a/b"));
    EXPECT_TRUE(utils::isSafeExternalUrl("https://example.com?q=1"));
    EXPECT_TRUE(utils::isSafeExternalUrl("https://example.com#anchor"));
}

TEST(LinkSafety, SchemeComparisonIsAsciiCaseInsensitive) {
    EXPECT_TRUE(utils::isSafeExternalUrl("HTTP://EXAMPLE.COM"));
    EXPECT_TRUE(utils::isSafeExternalUrl("Https://example.com"));
    EXPECT_TRUE(utils::isSafeExternalUrl("hTtP://example.com/x"));
    // Only the scheme is case-insensitive; the rest of the URL is preserved.
    EXPECT_TRUE(utils::isSafeExternalUrl("HTTPS://Example.COM/Path"));
}

TEST(LinkSafety, SurroundingWhitespaceIsTrimmed) {
    EXPECT_TRUE(utils::isSafeExternalUrl(" http://example.com "));
    EXPECT_TRUE(utils::isSafeExternalUrl("\t https://example.com\r\n"));
}

TEST(LinkSafety, RejectsDangerousSchemes) {
    EXPECT_FALSE(utils::isSafeExternalUrl("javascript:alert(1)"));
    EXPECT_FALSE(utils::isSafeExternalUrl("JavaScript:alert(1)"));
    EXPECT_FALSE(utils::isSafeExternalUrl(" javascript:alert(1)"));
    EXPECT_FALSE(utils::isSafeExternalUrl("java\nscript:alert(1)"));
    EXPECT_FALSE(utils::isSafeExternalUrl("vbscript:msgbox(1)"));
    EXPECT_FALSE(utils::isSafeExternalUrl("data:text/html,<script>alert(1)</script>"));
    EXPECT_FALSE(utils::isSafeExternalUrl("file:///C:/Windows/System32/cmd.exe"));
    EXPECT_FALSE(utils::isSafeExternalUrl("file://C:/x"));
    EXPECT_FALSE(utils::isSafeExternalUrl("shell:startup"));
    EXPECT_FALSE(utils::isSafeExternalUrl("shell:appsFolder\\x"));
    EXPECT_FALSE(utils::isSafeExternalUrl("ms-settings:privacy"));
    EXPECT_FALSE(utils::isSafeExternalUrl("ms-msdt:/id"));
    EXPECT_FALSE(utils::isSafeExternalUrl("cmd:calc.exe"));
    EXPECT_FALSE(utils::isSafeExternalUrl("ftp://example.com/file"));
    EXPECT_FALSE(utils::isSafeExternalUrl("mailto:user@example.com"));
    EXPECT_FALSE(utils::isSafeExternalUrl("tel:+123"));
    EXPECT_FALSE(utils::isSafeExternalUrl("about:blank"));
    EXPECT_FALSE(utils::isSafeExternalUrl("blob:https://example.com/uuid"));
}

TEST(LinkSafety, RejectsEmptyAndRelativeForms) {
    EXPECT_FALSE(utils::isSafeExternalUrl(""));
    EXPECT_FALSE(utils::isSafeExternalUrl("   "));
    EXPECT_FALSE(utils::isSafeExternalUrl("example.com"));
    EXPECT_FALSE(utils::isSafeExternalUrl("www.example.com"));
    EXPECT_FALSE(utils::isSafeExternalUrl("/path/to/page"));
    EXPECT_FALSE(utils::isSafeExternalUrl("./relative"));
    EXPECT_FALSE(utils::isSafeExternalUrl("../relative"));
    EXPECT_FALSE(utils::isSafeExternalUrl("#anchor"));
    EXPECT_FALSE(utils::isSafeExternalUrl("?query=1"));
    EXPECT_FALSE(utils::isSafeExternalUrl("mailto:"));
}

TEST(LinkSafety, RejectsMalformedHttpForms) {
    // Single slash after the scheme is not an authority prefix.
    EXPECT_FALSE(utils::isSafeExternalUrl("https:/slash"));
    EXPECT_FALSE(utils::isSafeExternalUrl("http:/example.com"));
    // Protocol-relative URL: no scheme at all.
    EXPECT_FALSE(utils::isSafeExternalUrl("//evil.com"));
    EXPECT_FALSE(utils::isSafeExternalUrl("//evil.com/path"));
    // UNC paths and backslash-normalized authority spoofing.
    EXPECT_FALSE(utils::isSafeExternalUrl("\\\\evil.com\\share"));
    EXPECT_FALSE(utils::isSafeExternalUrl("https://evil.example\\@good.example"));
    EXPECT_FALSE(utils::isSafeExternalUrl("https:\\\\evil.com"));
    // Empty authority.
    EXPECT_FALSE(utils::isSafeExternalUrl("https://"));
    EXPECT_FALSE(utils::isSafeExternalUrl("http://"));
    EXPECT_FALSE(utils::isSafeExternalUrl("https:///path"));
    EXPECT_FALSE(utils::isSafeExternalUrl("https://?q=1"));
    EXPECT_FALSE(utils::isSafeExternalUrl("https://#frag"));
}

TEST(LinkSafety, RejectsControlAndMarkupCharacters) {
    EXPECT_FALSE(utils::isSafeExternalUrl(std::string("https://example.com/\x01")));
    EXPECT_FALSE(utils::isSafeExternalUrl(std::string("https://example.com/\x7f")));
    EXPECT_FALSE(utils::isSafeExternalUrl("https://example.com/a b"));
    EXPECT_FALSE(utils::isSafeExternalUrl("https://example.com/\"quoted\""));
    EXPECT_FALSE(utils::isSafeExternalUrl("https://example.com/<tag>"));
    EXPECT_FALSE(utils::isSafeExternalUrl("https://example.com/>"));
    EXPECT_FALSE(utils::isSafeExternalUrl(std::string("https://example.com/\0x", 21)));
}

TEST(LinkSafety, SchemeLookalikesAreRejected) {
    EXPECT_FALSE(utils::isSafeExternalUrl("httpx://example.com"));
    EXPECT_FALSE(utils::isSafeExternalUrl("httpss://example.com"));
    EXPECT_FALSE(utils::isSafeExternalUrl("xhttp://example.com"));
    EXPECT_FALSE(utils::isSafeExternalUrl("http://"));
    EXPECT_FALSE(utils::isSafeExternalUrl("https:// "));
    EXPECT_FALSE(utils::isSafeExternalUrl("https://\texample.com"));
}

// ---------------------------------------------------------------------------
// isInternalPreviewUri — NavigationStarting lock
// ---------------------------------------------------------------------------

TEST(LinkSafety, InternalPreviewUriMatchesHostPage) {
    const char* host = "file:///C:/Users/work/AppData/Roaming/Notepad++/plugins/config/MarkdownNative/preview/index.html";
    EXPECT_TRUE(utils::isInternalPreviewUri(host, host));
    // ASCII case-insensitive.
    EXPECT_TRUE(utils::isInternalPreviewUri(
        "FILE:///c:/users/work/appdata/roaming/notepad++/plugins/config/markdownnative/PREVIEW/INDEX.HTML",
        host));
    // Query and fragment are ignored for identity; percent-escapes are decoded
    // (space in the path may arrive as %20 or raw).
    EXPECT_TRUE(utils::isInternalPreviewUri(
        "file:///C:/Users/work/AppData/Roaming/Notepad%2B%2B/plugins/config/MarkdownNative/preview/index.html?x=1#frag",
        "file:///C:/Users/work/AppData/Roaming/Notepad++/plugins/config/MarkdownNative/preview/index.html"));
    EXPECT_TRUE(utils::isInternalPreviewUri(
        "file:///C:/Users/work/My%20Docs/preview/index.html", "file:///C:/Users/work/My Docs/preview/index.html"));
    // Backslashes are tolerated (WebView2 may report them).
    EXPECT_TRUE(utils::isInternalPreviewUri(
        "file:///C:\\Users\\work\\preview\\index.html", "file:///C:/Users/work/preview/index.html"));
}

TEST(LinkSafety, InternalPreviewUriRejectsEverythingElse) {
    const char* host = "file:///C:/preview/index.html";
    EXPECT_FALSE(utils::isInternalPreviewUri("", host));
    EXPECT_FALSE(utils::isInternalPreviewUri("about:blank", host));
    EXPECT_FALSE(utils::isInternalPreviewUri("https://example.com", host));
    EXPECT_FALSE(utils::isInternalPreviewUri("http://example.com", host));
    EXPECT_FALSE(utils::isInternalPreviewUri("javascript:alert(1)", host));
    EXPECT_FALSE(utils::isInternalPreviewUri("data:text/html,hi", host));
    // Other files in the preview directory are NOT the internal document.
    EXPECT_FALSE(utils::isInternalPreviewUri("file:///C:/preview/other.html", host));
    EXPECT_FALSE(utils::isInternalPreviewUri("file:///C:/preview/index.html.evil", host));
    EXPECT_FALSE(utils::isInternalPreviewUri("file:///C:/preview/", host));
    // Different directory / traversal.
    EXPECT_FALSE(utils::isInternalPreviewUri("file:///C:/other/index.html", host));
    EXPECT_FALSE(utils::isInternalPreviewUri("file:///C:/preview/../index.html", host));
    // Embedded credentials / alternate authority.
    EXPECT_FALSE(utils::isInternalPreviewUri("file://evil.com/C:/preview/index.html", host));
    EXPECT_FALSE(utils::isInternalPreviewUri("file:///C:/preview/index.html@evil.com", host));
}

// ---------------------------------------------------------------------------
// isInternalPreviewResource — WebResourceRequested lock
// ---------------------------------------------------------------------------

TEST(LinkSafety, InternalPreviewResourceAllowsOnlyPreviewDirectory) {
    const char* dir = "file:///C:/Users/work/preview";
    EXPECT_TRUE(utils::isInternalPreviewResource("file:///C:/Users/work/preview/index.html", dir));
    EXPECT_TRUE(utils::isInternalPreviewResource("file:///C:/Users/work/preview/mdn-preview.js", dir));
    EXPECT_TRUE(utils::isInternalPreviewResource("file:///C:/Users/work/preview/img/pic.png", dir));
    // Trailing slash on the directory is accepted too.
    EXPECT_TRUE(utils::isInternalPreviewResource(
        "file:///C:/Users/work/preview/mdn-preview.js", "file:///C:/Users/work/preview/"));
    // Case-insensitive scheme and path.
    EXPECT_TRUE(utils::isInternalPreviewResource(
        "FILE:///c:/users/work/PREVIEW/index.html", dir));
}

TEST(LinkSafety, InternalPreviewResourceRejectsExternalAndTraversal) {
    const char* dir = "file:///C:/Users/work/preview";
    EXPECT_FALSE(utils::isInternalPreviewResource("", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("https://example.com/img.png", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("http://example.com/mdn-preview.js", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("https://example.com/", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("data:image/png;base64,AAAA", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("file:///C:/Users/work/secret.txt", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("file:///C:/Users/work/preview2/index.html", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("file:///C:/Users/work/preview/../secret.txt", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("file:///C:/Users/work/preview/./index.html", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("file:///C:/Users/work/preview//index.html", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("file:///C:/Users/work/preview/", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("file:///C:/Users/work/preview/%2e%2e/secret.txt", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("file://evil.com/C:/Users/work/preview/index.html", dir));
    EXPECT_FALSE(utils::isInternalPreviewResource("javascript:alert(1)", dir));
}

// ---------------------------------------------------------------------------
// parseLinkClickMessage — protocol frame validation
// ---------------------------------------------------------------------------

TEST(LinkSafety, ParseLinkClickValid) {
    std::string url;
    ASSERT_TRUE(render::parseLinkClickMessage(
        "{\"type\":\"linkClick\",\"v\":1,\"url\":\"https://example.com/a?b=1#c\"}", url));
    EXPECT_EQ(url, "https://example.com/a?b=1#c");
}

TEST(LinkSafety, ParseLinkClickDecodesJsonEscapes) {
    std::string url;
    ASSERT_TRUE(render::parseLinkClickMessage(
        "{\"type\":\"linkClick\",\"v\":1,\"url\":\"https://example.com/a\\\"b\\\\c\\u041f\\u0440\\u0438\\u0432\\u0435\\u0442\"}",
        url));
    EXPECT_EQ(url, "https://example.com/a\"b\\c\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82");
}

TEST(LinkSafety, ParseLinkClickIgnoresUnknownKeysAndKeyOrder) {
    std::string url;
    ASSERT_TRUE(render::parseLinkClickMessage(
        "{\"v\":1,\"extra\":{\"a\":[1,true,null]},\"url\":\"http://example.com\",\"type\":\"linkClick\"}",
        url));
    EXPECT_EQ(url, "http://example.com");
    ASSERT_TRUE(render::parseLinkClickMessage(
        "  { \"url\" : \"https://example.com\" , \"type\" : \"linkClick\" , \"v\" : 1 }  ", url));
    EXPECT_EQ(url, "https://example.com");
}

TEST(LinkSafety, ParseLinkClickRejectsMalformedFrames) {
    std::string url;
    // Wrong message type.
    EXPECT_FALSE(render::parseLinkClickMessage(
        "{\"type\":\"sectionsChanged\",\"v\":1,\"url\":\"https://example.com\"}", url));
    // Wrong protocol version.
    EXPECT_FALSE(render::parseLinkClickMessage(
        "{\"type\":\"linkClick\",\"v\":2,\"url\":\"https://example.com\"}", url));
    // Missing fields.
    EXPECT_FALSE(render::parseLinkClickMessage(
        "{\"type\":\"linkClick\",\"v\":1}", url));
    EXPECT_FALSE(render::parseLinkClickMessage(
        "{\"type\":\"linkClick\",\"url\":\"https://example.com\"}", url));
    EXPECT_FALSE(render::parseLinkClickMessage(
        "{\"v\":1,\"url\":\"https://example.com\"}", url));
    // url is not a string.
    EXPECT_FALSE(render::parseLinkClickMessage(
        "{\"type\":\"linkClick\",\"v\":1,\"url\":123}", url));
    // Not JSON / empty / not an object.
    EXPECT_FALSE(render::parseLinkClickMessage("not json", url));
    EXPECT_FALSE(render::parseLinkClickMessage("", url));
    EXPECT_FALSE(render::parseLinkClickMessage("[]", url));
    EXPECT_FALSE(render::parseLinkClickMessage("{}", url));
    // Trailing garbage after the object.
    EXPECT_FALSE(render::parseLinkClickMessage(
        "{\"type\":\"linkClick\",\"v\":1,\"url\":\"https://example.com\"} extra", url));
    // Unterminated string.
    EXPECT_FALSE(render::parseLinkClickMessage(
        "{\"type\":\"linkClick\",\"v\":1,\"url\":\"https://example.com}", url));
}

TEST(LinkSafety, ParseLinkClickDoesNotValidateUrlPolicy) {
    // The frame parser only validates shape: a javascript: URL parses fine and
    // must then be rejected by isSafeExternalUrl (two independent layers).
    std::string url;
    ASSERT_TRUE(render::parseLinkClickMessage(
        "{\"type\":\"linkClick\",\"v\":1,\"url\":\"javascript:alert(1)\"}", url));
    EXPECT_EQ(url, "javascript:alert(1)");
    EXPECT_FALSE(utils::isSafeExternalUrl(url));
}

} // namespace mn
