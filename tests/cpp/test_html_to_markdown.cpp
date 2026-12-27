// Unit tests for the clipboard HTML (CF_HTML) -> Markdown converter.
#include <gtest/gtest.h>

#include <string>

#include "edit/html_to_markdown.h"

namespace mn::edit {

// --- CF_HTML header / fragment ---------------------------------------------

namespace {

// Builds a realistic CF_HTML clipboard payload with byte offsets filled in
// after the header is assembled (the header itself is fixed-width padding,
// so two passes are enough).
std::string makeCfHtml(const std::string& fragment,
                       const std::string& charset = "",
                       bool withHtmlWrapper = true) {
    const std::string templateHeader =
        "Version:0.9\r\n"
        "StartHTML:0000000000\r\n"
        "EndHTML:0000000000\r\n"
        "StartFragment:0000000000\r\n"
        "EndFragment:0000000000\r\n" +
        (charset.empty() ? std::string() : "charset=" + charset + "\r\n") +
        (withHtmlWrapper ? std::string() : std::string());
    const std::string startMarker = "<!--StartFragment-->";
    const std::string endMarker = "<!--EndFragment-->";
    const std::string prefix = "<html><body>";
    const std::string suffix = "</body></html>";

    const size_t headerLen = templateHeader.size();
    const size_t htmlStart = headerLen;
    const size_t bodyStart = htmlStart + prefix.size();
    const size_t fragStart = bodyStart + startMarker.size();
    const size_t fragEnd = fragStart + fragment.size();
    const size_t bodyEnd = fragEnd + endMarker.size();
    const size_t htmlEnd = bodyEnd + suffix.size();

    auto pad10 = [](size_t v) {
        std::string s = std::to_string(v);
        return std::string(10 - s.size(), '0') + s;
    };
    std::string header =
        "Version:0.9\r\n"
        "StartHTML:" + pad10(htmlStart) + "\r\n" +
        "EndHTML:" + pad10(htmlEnd) + "\r\n" +
        "StartFragment:" + pad10(fragStart) + "\r\n" +
        "EndFragment:" + pad10(fragEnd) + "\r\n" +
        (charset.empty() ? std::string() : "charset=" + charset + "\r\n");
    EXPECT_EQ(header.size(), headerLen);
    return header + prefix + startMarker + fragment + endMarker + suffix;
}

const std::string kWordStyle = "font-family:Arial;font-size:12pt;";

void expectMd(const std::string& html, const std::string& expected) {
    EXPECT_EQ(htmlToMarkdown(html), expected);
}

} // namespace

TEST(CfHtml, ParsesHeaderOffsetsAndCharset) {
    const std::string raw = makeCfHtml("<p>hi</p>", "windows-1251");
    const CfHtmlHeader h = parseCfHtmlHeader(raw);
    EXPECT_TRUE(h.valid);
    EXPECT_TRUE(h.hasFragment);
    EXPECT_TRUE(h.hasHtml);
    EXPECT_EQ(h.charset, "windows-1251");
    EXPECT_LT(h.startFragment, h.endFragment);
    EXPECT_EQ(raw.substr(h.startFragment, h.endFragment - h.startFragment), "<p>hi</p>");
}

TEST(CfHtml, ExtractsFragmentByOffsets) {
    const std::string raw = makeCfHtml("<b>frag</b>");
    const CfHtmlFragment f = extractCfHtmlFragment(raw);
    EXPECT_TRUE(f.fromFragment);
    EXPECT_EQ(f.bytes, "<b>frag</b>");
}

TEST(CfHtml, ToleratesLfHeadersAndZeroPadding) {
    // Some producers emit LF-only headers; offsets may be padded or not.
    const std::string prefix = "<html><body><!--StartFragment-->";
    const std::string fragment = "<p>ok</p>";
    const std::string suffix = "<!--EndFragment--></body></html>";
    std::string head =
        "Version:0.9\n"
        "StartHTML:0000000000\n"
        "EndHTML:0000000000\n"
        "StartFragment:0000000000\n"
        "EndFragment:0000000000\n";
    const size_t hs = head.size();
    const size_t fs = hs + prefix.size();
    const size_t fe = fs + fragment.size();
    const size_t he = fe + suffix.size();
    auto pad = [](size_t v) {
        std::string s = std::to_string(v);
        return std::string(10 - s.size(), '0') + s;
    };
    head = "Version:0.9\n"
           "StartHTML:" + pad(hs) + "\n" +
           "EndHTML:" + pad(he) + "\n" +
           "StartFragment:" + pad(fs) + "\n" +
           "EndFragment:" + pad(fe) + "\n";
    const std::string built = head + prefix + fragment + suffix;
    const CfHtmlFragment f = extractCfHtmlFragment(built);
    EXPECT_TRUE(f.fromFragment);
    EXPECT_EQ(f.bytes, fragment);

    // Unpadded (short) offsets must parse too. The header length depends on
    // the offset digit counts, so iterate to the fixed point.
    size_t h = 0;
    for (int pass = 0; pass < 8; ++pass) {
        const std::string candidate = "Version:0.9\nStartHTML:" + std::to_string(h) +
                                      "\nEndHTML:" + std::to_string(h + prefix.size() +
                                                                   fragment.size() + suffix.size()) +
                                      "\nStartFragment:" +
                                      std::to_string(h + prefix.size()) + "\nEndFragment:" +
                                      std::to_string(h + prefix.size() + fragment.size()) +
                                      "\n";
        if (candidate.size() == h) {
            break;
        }
        h = candidate.size();
    }
    const std::string unpadded =
        "Version:0.9\nStartHTML:" + std::to_string(h) + "\nEndHTML:" +
        std::to_string(h + prefix.size() + fragment.size() + suffix.size()) +
        "\nStartFragment:" + std::to_string(h + prefix.size()) + "\nEndFragment:" +
        std::to_string(h + prefix.size() + fragment.size()) + "\n" + prefix + fragment +
        suffix;
    EXPECT_EQ(unpadded.size(), h + prefix.size() + fragment.size() + suffix.size());
    const CfHtmlFragment f2 = extractCfHtmlFragment(unpadded);
    EXPECT_TRUE(f2.fromFragment);
    EXPECT_EQ(f2.bytes, fragment);
}

TEST(CfHtml, FallsBackToStartEndHtmlWhenNoFragmentOffsets) {
    const std::string raw = makeCfHtml("<p>frag</p>");
    const CfHtmlHeader h = parseCfHtmlHeader(raw);
    // Strip the fragment offsets from the header and keep only StartHTML/EndHTML.
    std::string noFrag = raw;
    const size_t sf = noFrag.find("StartFragment:");
    const size_t ef = noFrag.find("EndFragment:");
    ASSERT_NE(sf, std::string::npos);
    ASSERT_NE(ef, std::string::npos);
    noFrag.replace(ef, 14, "             ");
    noFrag.replace(sf, 14, "             ");
    const std::string html = noFrag.substr(h.startHtml, h.endHtml - h.startHtml);
    EXPECT_NE(html.find("<p>frag</p>"), std::string::npos);
    const CfHtmlFragment f = extractCfHtmlFragment(noFrag);
    EXPECT_FALSE(f.fromFragment);
    EXPECT_NE(std::string(f.bytes).find("<p>frag</p>"), std::string::npos);
}

TEST(CfHtml, StripsUtf8BomFromFragment) {
    const std::string raw = makeCfHtml("\xEF\xBB\xBF<p>bom</p>");
    const CfHtmlFragment f = extractCfHtmlFragment(raw);
    EXPECT_EQ(f.bytes, "<p>bom</p>");
    EXPECT_EQ(htmlToMarkdown(f.bytes), "bom");
}

TEST(CfHtml, BareHtmlWithoutHeaderIsTakenWhole) {
    const std::string raw = "<p>plain <b>html</b></p>";
    const CfHtmlFragment f = extractCfHtmlFragment(raw);
    EXPECT_FALSE(f.fromFragment);
    EXPECT_EQ(f.bytes, raw);
    EXPECT_EQ(htmlToMarkdown(f.bytes), "plain **html**");
}

TEST(CfHtml, CharsetFromMetaTag) {
    const std::string html =
        "<html><head><meta charset=\"windows-1252\"></head><body>x</body></html>";
    EXPECT_EQ(detectCharsetFromHtml(html), "windows-1252");
    const std::string httpEquiv =
        "<meta http-equiv=\"Content-Type\" content=\"text/html; charset=Windows-1251\">";
    EXPECT_EQ(detectCharsetFromHtml(httpEquiv), "windows-1251");
    EXPECT_EQ(detectCharsetFromHtml("<p>no meta</p>"), "");
}

// --- Block elements ---------------------------------------------------------

TEST(HtmlToMarkdown, Headings) {
    expectMd("<h1>One</h1>", "# One");
    expectMd("<h2>Two</h2>", "## Two");
    expectMd("<h3>Three</h3>", "### Three");
    expectMd("<h6>Six</h6>", "###### Six");
    expectMd("<h2>  Multi   space </h2>", "## Multi space");
}

TEST(HtmlToMarkdown, Paragraph) {
    expectMd("<p>Hello world</p>", "Hello world");
    expectMd("<p>First</p><p>Second</p>", "First\n\nSecond");
}

TEST(HtmlToMarkdown, BoldAndItalic) {
    expectMd("<p>a <strong>bold</strong> b</p>", "a **bold** b");
    expectMd("<p>a <b>bold</b> b</p>", "a **bold** b");
    expectMd("<p>a <em>em</em> b</p>", "a *em* b");
    expectMd("<p>a <i>it</i> b</p>", "a *it* b");
    expectMd("<p><strong><em>both</em></strong></p>", "***both***");
    expectMd("<p><em>a <strong>b</strong> c</em></p>", "*a **b** c*");
}

TEST(HtmlToMarkdown, InlineCode) {
    expectMd("<p>use <code>foo()</code> here</p>", "use `foo()` here");
    expectMd("<p><code>a`b</code></p>", "``a`b``");
    expectMd("<p><code>  spaced  </code></p>", "`spaced`");
}

TEST(HtmlToMarkdown, PreBlock) {
    expectMd("<pre>line1\nline2</pre>", "    line1\n    line2");
    expectMd("<pre><code>int x = 1;\nreturn x;</code></pre>",
             "    int x = 1;\n    return x;");
    // Code content is literal: no Markdown escaping, no whitespace collapsing.
    expectMd("<pre>a * b  [x]</pre>", "    a * b  [x]");
    // Embedded <br> in <pre> is a newline.
    expectMd("<pre>a<br>b</pre>", "    a\n    b");
}

TEST(HtmlToMarkdown, Link) {
    expectMd("<p><a href=\"https://example.com\">Example</a></p>",
             "[Example](https://example.com)");
    expectMd("<p><a href=\"https://e.com/a b\">x</a></p>", "[x](https://e.com/a%20b)");
    // Unsafe schemes are dropped, link text is kept.
    expectMd("<p><a href=\"javascript:alert(1)\">click</a></p>", "click");
    // Missing href: plain text.
    expectMd("<p><a>plain</a></p>", "plain");
}

TEST(HtmlToMarkdown, Image) {
    expectMd("<p><img src=\"pic.png\" alt=\"A pic\"></p>", "![A pic](pic.png)");
    expectMd("<img src=\"x.png\">", "![](x.png)");
    expectMd("<p><img src=\"x.png\" alt=\"a_b\"></p>", "![a\\_b](x.png)");
    expectMd("<p><img src=\"javascript:evil()\" alt=\"alt\"></p>", "alt");
}

TEST(HtmlToMarkdown, UnorderedList) {
    expectMd("<ul><li>one</li><li>two</li></ul>", "- one\n- two");
    expectMd("<p>intro</p><ul><li>a</li></ul>", "intro\n\n- a");
    expectMd("<ul><li><p>para item</p></li></ul>", "- para item");
}

TEST(HtmlToMarkdown, NestedUnorderedList) {
    const std::string html =
        "<ul>"
        "<li>one<ul><li>one.one</li><li>one.two</li></ul></li>"
        "<li>two</li>"
        "</ul>";
    const std::string expected =
        "- one\n"
        "    - one.one\n"
        "    - one.two\n"
        "- two";
    EXPECT_EQ(htmlToMarkdown(html), expected);
}

TEST(HtmlToMarkdown, DeeplyNestedList) {
    const std::string html =
        "<ul><li>a<ul><li>b<ul><li>c</li></ul></li></ul></li></ul>";
    const std::string expected = "- a\n    - b\n        - c";
    EXPECT_EQ(htmlToMarkdown(html), expected);
}

TEST(HtmlToMarkdown, OrderedList) {
    expectMd("<ol><li>first</li><li>second</li></ol>", "1. first\n2. second");
    expectMd("<ol start=\"3\"><li>three</li><li>four</li></ol>", "3. three\n4. four");
    expectMd("<ol><li>a<ol><li>b</li></ol></li></ol>", "1. a\n    1. b");
}

TEST(HtmlToMarkdown, Blockquote) {
    expectMd("<blockquote><p>quoted</p></blockquote>", "> quoted");
    expectMd("<blockquote><p>one</p><p>two</p></blockquote>", "> one\n>\n> two");
    expectMd("<blockquote><p>a</p><blockquote><p>b</p></blockquote></blockquote>",
             "> a\n>\n> > b");
}

TEST(HtmlToMarkdown, Table) {
    const std::string html =
        "<table>"
        "<thead><tr><th>Name</th><th>Age</th></tr></thead>"
        "<tbody><tr><td>Alice</td><td>30</td></tr>"
        "<tr><td>Bob</td><td>25</td></tr></tbody>"
        "</table>";
    const std::string expected =
        "| Name | Age |\n"
        "| --- | --- |\n"
        "| Alice | 30 |\n"
        "| Bob | 25 |";
    EXPECT_EQ(htmlToMarkdown(html), expected);
}

TEST(HtmlToMarkdown, TablePadsRaggedRowsAndEscapesPipes) {
    const std::string html =
        "<table><tr><th>H1</th><th>H2</th><th>H3</th></tr>"
        "<tr><td>a|b</td><td>c</td></tr></table>";
    const std::string expected =
        "| H1 | H2 | H3 |\n"
        "| --- | --- | --- |\n"
        "| a\\|b | c |  |";
    EXPECT_EQ(htmlToMarkdown(html), expected);
}

TEST(HtmlToMarkdown, BrInParagraph) {
    expectMd("<p>one<br>two</p>", "one  \ntwo");
    expectMd("<p>one<br/>two</p>", "one  \ntwo");
    expectMd("<p>one <br> two</p>", "one  \ntwo");
}

TEST(HtmlToMarkdown, Hr) {
    expectMd("<p>a</p><hr><p>b</p>", "a\n\n----------\n\nb");
    expectMd("<hr/>", "----------");
}

TEST(HtmlToMarkdown, SkipsStyleScriptAndMedia) {
    expectMd("<style>p { color: red; }</style><p>text</p>", "text");
    expectMd("<p>before</p><script>alert('x < y')</script><p>after</p>",
             "before\n\nafter");
    expectMd("<p>a <span style=\"color:red\">styled</span> b</p>", "a styled b");
    expectMd("<p>a<img src=\"x.png\">b</p>", "a![](x.png)b");
}

TEST(HtmlToMarkdown, DropsMediaAndEmbeddedContent) {
    expectMd("<p>a</p><video><source src=\"v.mp4\">fallback</video><p>b</p>", "a\n\nb");
    expectMd("<p>a</p><iframe src=\"https://x\">inner</iframe><p>b</p>", "a\n\nb");
    expectMd("<p>a</p><svg><text>vector</text></svg><p>b</p>", "a\n\nb");
    expectMd("<p>a</p><canvas>canvas fallback</canvas><p>b</p>", "a\n\nb");
    expectMd("<p>a</p><object data=\"x\">obj</object><p>b</p>", "a\n\nb");
    expectMd("<p>a</p><noscript>enable js</noscript><p>b</p>", "a\n\nb");
}

// --- Entities ---------------------------------------------------------------

TEST(HtmlToMarkdown, NamedEntities) {
    expectMd("<p>Tom &amp; Jerry</p>", "Tom & Jerry");
    expectMd("<p>&lt;tag&gt;</p>", "\\<tag\\>");
    expectMd("<p>&quot;hi&quot; &#39;x&#39;</p>", "\"hi\" 'x'");
    expectMd("<p>a&nbsp;b</p>", "a b");
    expectMd("<p>&mdash; &ndash; &hellip; &copy;</p>", "\xE2\x80\x94 \xE2\x80\x93 \xE2\x80\xA6 \xC2\xA9");
    // Unknown entity stays literal, the ampersand is not Markdown-escaped.
    expectMd("<p>&unknown; &amp;more</p>", "&unknown; &more");
}

TEST(HtmlToMarkdown, NumericEntities) {
    expectMd("<p>&#65;&#66;&#67;</p>", "ABC");
    expectMd("<p>&#x41;&#x42;</p>", "AB");
    expectMd("<p>&#8212;</p>", "\xE2\x80\x94");       // em dash
    expectMd("<p>&#x1F600;</p>", "\xF0\x9F\x98\x80"); // U+1F600
    expectMd("<p>&#0;</p>", "");                      // NUL dropped
    expectMd("<p>&#x110000;</p>", "\xEF\xBF\xBD");    // out of range -> U+FFFD
}

TEST(HtmlToMarkdown, EntitiesInAttributes) {
    expectMd("<p><a href=\"https://e.com/?a=1&amp;b=2\">q</a></p>",
             "[q](https://e.com/?a=1&b=2)");
    expectMd("<p><img src=\"a.png\" alt=\"Tom &amp; Jerry\"></p>",
             "![Tom & Jerry](a.png)");
}

// --- Formatting details -----------------------------------------------------

TEST(HtmlToMarkdown, EscapesMarkdownSpecialsInText) {
    expectMd("<p>2 * 3 = 6 and a_b</p>", "2 \\* 3 = 6 and a\\_b");
    expectMd("<p>[not a link](x)</p>", "\\[not a link\\](x)");
    expectMd("<p>a &lt; b</p>", "a \\< b");
}

TEST(HtmlToMarkdown, ParagraphsInsideDivAndSection) {
    expectMd("<div><div><p>a</p></div><p>b</p></div>", "a\n\nb");
    expectMd("<section><h2>T</h2><p>body</p></section>", "## T\n\nbody");
}

TEST(HtmlToMarkdown, WordStyleSpansAndNewlines) {
    expectMd("<p class=\"MsoNormal\" style=\"" + kWordStyle + "\">Hello   " +
                 "<span style=\"font-weight:bold\">world</span></p>",
             "Hello world");
    expectMd("<p>a\n   b</p>", "a b");
}

TEST(HtmlToMarkdown, EmptyAndWhitespaceOnly) {
    EXPECT_EQ(htmlToMarkdown(""), "");
    EXPECT_EQ(htmlToMarkdown("   \n\t "), "");
    EXPECT_EQ(htmlToMarkdown("<p></p><p> </p>"), "");
    EXPECT_EQ(htmlToMarkdown("<strong></strong>"), "");
}

TEST(HtmlToMarkdown, FullBrowserFragment) {
    // Typical Chrome "Copy" fragment shape.
    const std::string fragment =
        "<!--StartFragment--><h2>Title</h2>"
        "<p>Hello <strong>world</strong> and <a href=\"https://example.com\">link</a>.</p>"
        "<ul><li>one</li><li>two<ul><li>deep</li></ul></li></ul>"
        "<pre><code>code()</code></pre>"
        "<!--EndFragment-->";
    const std::string raw = makeCfHtml(fragment);
    const CfHtmlFragment f = extractCfHtmlFragment(raw);
    ASSERT_TRUE(f.fromFragment);
    const std::string md = htmlToMarkdown(f.bytes);
    const std::string expected =
        "## Title\n\n"
        "Hello **world** and [link](https://example.com).\n\n"
        "- one\n"
        "- two\n"
        "    - deep\n\n"
        "    code()";
    EXPECT_EQ(md, expected);
}

TEST(HtmlToMarkdown, WithLineEndings) {
    EXPECT_EQ(withLineEndings("a\nb\nc", "\r\n"), "a\r\nb\r\nc");
    EXPECT_EQ(withLineEndings("a\r\nb\rc", "\n"), "a\nb\nc");
    EXPECT_EQ(withLineEndings("a\nb", "\n"), "a\nb");
    EXPECT_EQ(withLineEndings("", "\r\n"), "");
}

} // namespace mn::edit
