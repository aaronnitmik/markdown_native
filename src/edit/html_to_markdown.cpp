// MarkdownNative — clipboard HTML (CF_HTML) to Markdown conversion.
// Pure logic: no Win32/Scintilla dependency (see edit/paste_command.cpp for
// the clipboard/Scintilla boundary).
//
// The converter is a streaming tokenizer plus a small stack of open block
// frames (no DOM): each frame accumulates the Markdown for the block it
// represents; when a block closes it is rendered and appended to its parent.
#include "edit/html_to_markdown.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace mn::edit {
namespace {

// ---------------------------------------------------------------------------
// Character helpers
// ---------------------------------------------------------------------------

bool isAsciiAlpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isAsciiDigit(char c) {
    return c >= '0' && c <= '9';
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

char lowerAsciiChar(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isSpaceChar(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::string toLower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = lowerAsciiChar(c);
    }
    return out;
}

bool startsWithNoCase(std::string_view s, std::string_view prefix) {
    if (s.size() < prefix.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (lowerAsciiChar(s[i]) != lowerAsciiChar(prefix[i])) {
            return false;
        }
    }
    return true;
}

std::string_view trimView(std::string_view s) {
    size_t begin = 0;
    size_t end = s.size();
    while (begin < end && isSpaceChar(s[begin])) {
        ++begin;
    }
    while (end > begin && isSpaceChar(s[end - 1])) {
        --end;
    }
    return s.substr(begin, end - begin);
}

bool isAllWhitespace(std::string_view s) {
    for (char c : s) {
        if (!isSpaceChar(c)) {
            return false;
        }
    }
    return true;
}

std::string trimCopy(std::string_view s) {
    return std::string(trimView(s));
}

// ---------------------------------------------------------------------------
// UTF-8 / HTML entities
// ---------------------------------------------------------------------------

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// HTML5 maps numeric references in 0x80..0x9F through Windows-1252.
constexpr uint32_t kCp1252Map[32] = {
    0x20AC, 0x0000, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0x0000, 0x017D, 0x0000, 0x0000, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x0000, 0x017E, 0x0178};

struct NamedEntity {
    std::string_view name;
    std::string_view utf8;
};

constexpr NamedEntity kNamedEntities[] = {
    {"amp", "&"},        {"lt", "<"},         {"gt", ">"},         {"quot", "\""},
    {"apos", "'"},       {"nbsp", " "},       {"ensp", " "},       {"emsp", " "},
    {"thinsp", " "},     {"shy", ""},         {"zwj", ""},         {"zwnj", ""},
    {"mdash", "\xE2\x80\x94"}, {"ndash", "\xE2\x80\x93"}, {"hellip", "\xE2\x80\xA6"},
    {"laquo", "\xC2\xAB"},     {"raquo", "\xC2\xBB"},     {"lsaquo", "\xE2\x80\xB9"},
    {"rsaquo", "\xE2\x80\xBA"}, {"copy", "\xC2\xA9"},     {"reg", "\xC2\xAE"},
    {"trade", "\xE2\x84\xA2"},  {"bull", "\xE2\x80\xA2"},  {"middot", "\xC2\xB7"},
    {"lsquo", "\xE2\x80\x98"},  {"rsquo", "\xE2\x80\x99"},  {"ldquo", "\xE2\x80\x9C"},
    {"rdquo", "\xE2\x80\x9D"},  {"times", "\xC3\x97"},     {"divide", "\xC3\xB7"},
    {"deg", "\xC2\xB0"},        {"euro", "\xE2\x82\xAC"},  {"pound", "\xC2\xA3"},
    {"yen", "\xC2\xA5"},        {"cent", "\xC2\xA2"},      {"sect", "\xC2\xA7"},
    {"para", "\xC2\xB6"},       {"plusmn", "\xC2\xB1"},    {"frac12", "\xC2\xBD"},
    {"frac14", "\xC2\xBC"},     {"frac34", "\xC2\xBE"},    {"larr", "\xE2\x86\x90"},
    {"uarr", "\xE2\x86\x91"},   {"rarr", "\xE2\x86\x92"},  {"darr", "\xE2\x86\x93"},
    {"harr", "\xE2\x86\x94"},   {"dagger", "\xE2\x80\xA0"}, {"permil", "\xE2\x80\xB0"},
    {"prime", "\xE2\x80\xB2"},  {"Prime", "\xE2\x80\xB3"}, {"minus", "\xE2\x88\x92"},
    {"le", "\xE2\x89\xA4"},     {"ge", "\xE2\x89\xA5"},    {"ne", "\xE2\x89\xA0"},
    {"asymp", "\xE2\x89\x88"},  {"infin", "\xE2\x88\x9E"}, {"radic", "\xE2\x88\x9A"},
    {"sum", "\xE2\x88\x91"},    {"prod", "\xE2\x88\x8F"},  {"tab", "\t"},
    {"newline", "\n"},          {"colon", ":"},           {"sol", "/"},
};

const char* lookupNamedEntity(std::string_view name) {
    for (const NamedEntity& e : kNamedEntities) {
        if (e.name == name) {
            return e.utf8.data();
        }
    }
    return nullptr;
}

// Decodes one entity starting at s[pos] == '&'. Returns bytes consumed (0 when
// the text is not a recognized entity and should stay literal).
size_t decodeEntityAt(std::string_view s, size_t pos, std::string& out) {
    if (pos >= s.size() || s[pos] != '&') {
        return 0;
    }
    size_t i = pos + 1;
    if (i >= s.size()) {
        return 0;
    }
    if (s[i] == '#') {
        ++i;
        bool hex = false;
        if (i < s.size() && (s[i] == 'x' || s[i] == 'X')) {
            hex = true;
            ++i;
        }
        const size_t digitsStart = i;
        uint32_t cp = 0;
        bool overflow = false;
        while (i < s.size()) {
            int d = hex ? hexValue(s[i]) : (isAsciiDigit(s[i]) ? s[i] - '0' : -1);
            if (d < 0) {
                break;
            }
            if (cp <= 0x10FFFF) {
                cp = cp * (hex ? 16u : 10u) + static_cast<uint32_t>(d);
            } else {
                overflow = true;
            }
            ++i;
        }
        if (i == digitsStart) {
            return 0;
        }
        if (i < s.size() && s[i] == ';') {
            ++i;
        }
        if (cp >= 0x80 && cp <= 0x9F && kCp1252Map[cp - 0x80] != 0) {
            cp = kCp1252Map[cp - 0x80];
        }
        if (overflow || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
            cp = 0xFFFD;
        }
        if (cp != 0) {
            appendUtf8(out, cp);
        }
        return i - pos;
    }

    const size_t nameStart = i;
    while (i < s.size() && i - nameStart < 32 &&
           (isAsciiAlpha(s[i]) || isAsciiDigit(s[i]))) {
        ++i;
    }
    if (i == nameStart || i >= s.size() || s[i] != ';') {
        return 0;
    }
    const char* rep = lookupNamedEntity(s.substr(nameStart, i - nameStart));
    if (rep == nullptr) {
        return 0;
    }
    out += rep;
    return (i + 1) - pos;
}

void decodeEntities(std::string_view in, std::string& out) {
    size_t i = 0;
    while (i < in.size()) {
        if (in[i] == '&') {
            const size_t consumed = decodeEntityAt(in, i, out);
            if (consumed > 0) {
                i += consumed;
                continue;
            }
        }
        out += in[i];
        ++i;
    }
}

std::string normalizeNewlines(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            out += '\n';
        } else {
            out += text[i];
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// CF_HTML header / fragment
// ---------------------------------------------------------------------------

bool parseOffset(std::string_view value, size_t& out) {
    value = trimView(value);
    if (value.empty()) {
        return false;
    }
    size_t v = 0;
    constexpr size_t kMax = std::numeric_limits<size_t>::max();
    for (char c : value) {
        if (!isAsciiDigit(c)) {
            return false;
        }
        if (v > (kMax - 9) / 10) {
            return false;
        }
        v = v * 10 + static_cast<size_t>(c - '0');
    }
    out = v;
    return true;
}

// Looks for "charset=<value>" (case-insensitive) anywhere in `s`, including
// inside a Content-Type value or a quoted meta attribute.
bool extractCharsetValue(std::string_view s, std::string& out) {
    const std::string lower = toLower(s);
    size_t pos = 0;
    while ((pos = lower.find("charset", pos)) != std::string::npos) {
        size_t i = pos + 7;
        while (i < lower.size() && (lower[i] == ' ' || lower[i] == '\t')) {
            ++i;
        }
        if (i >= lower.size() || lower[i] != '=') {
            pos += 7;
            continue;
        }
        ++i;
        while (i < lower.size() && (lower[i] == ' ' || lower[i] == '\t')) {
            ++i;
        }
        std::string value;
        if (i < lower.size() && (lower[i] == '"' || lower[i] == '\'')) {
            const char quote = lower[i++];
            while (i < lower.size() && lower[i] != quote) {
                if (lower[i] != ' ' && lower[i] != '\t') {
                    value += lower[i];
                }
                ++i;
            }
        } else {
            while (i < lower.size() && lower[i] != ';' && lower[i] != ' ' &&
                   lower[i] != '\t' && lower[i] != '>' && lower[i] != '"' &&
                   lower[i] != '\'') {
                value += lower[i];
                ++i;
            }
        }
        if (!value.empty()) {
            out = value;
            return true;
        }
        pos += 7;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Converter internals
// ---------------------------------------------------------------------------

// Placeholder emitted for <br>; expanded according to the enclosing block.
constexpr char kBreakMark = '\x01';

enum class FrameKind {
    Root,
    Other,       // div/section/...: transparent block container
    Paragraph,
    Heading,
    Pre,
    Blockquote,
    List,
    ListItem,
    Table,
    TableRow,
    TableCell,
};

struct NestedBlock {
    bool isList = false;
    std::string text;
};

struct ListItemData {
    std::string marker;
    std::string text;
    std::vector<NestedBlock> nested;
};

struct Frame {
    FrameKind kind = FrameKind::Root;
    std::string md;

    // List
    bool ordered = false;
    int nextNumber = 1;
    std::vector<ListItemData> items;

    // ListItem
    std::vector<NestedBlock> nested;
    bool mdFromBlock = false;

    // Heading
    int level = 0;

    // Table / TableRow
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> cells;
};

enum class StyleKind { Bold, Italic, Strike, Code, Link };

struct Style {
    StyleKind kind = StyleKind::Bold;
    std::string open;
    std::string close;
    std::string* target = nullptr;
    size_t contentStart = 0;
    bool opened = false;
};

struct Attr {
    std::string name;
    std::string value;
};

struct Tag {
    std::string name;
    std::vector<Attr> attrs;
    bool selfClosing = false;
};

const std::string* findAttr(const Tag& tag, std::string_view name) {
    for (const Attr& a : tag.attrs) {
        if (a.name == name) {
            return &a.value;
        }
    }
    return nullptr;
}

// Tags whose entire content is dropped (styles, scripts, media, form fields).
bool isDropContentTag(std::string_view name) {
    static constexpr std::string_view kTags[] = {
        "style",  "script", "noscript", "template", "head",   "title",  "svg",
        "canvas", "iframe", "object",   "embed",    "video",  "audio",  "select",
        "option", "optgroup", "textarea", "button", "math",   "map",    "caption",
        "noframes", "frameset", "dialog",
    };
    for (std::string_view t : kTags) {
        if (name == t) {
            return true;
        }
    }
    return false;
}

// Void tags whose content is nothing: skip them entirely.
bool isDropVoidTag(std::string_view name) {
    static constexpr std::string_view kTags[] = {
        "link", "meta", "base", "input", "wbr", "area", "param", "source", "track", "col",
        "frame", "keygen",
    };
    for (std::string_view t : kTags) {
        if (name == t) {
            return true;
        }
    }
    return false;
}

int headingLevel(std::string_view name) {
    if (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6') {
        return name[1] - '0';
    }
    return 0;
}

bool isBlockTag(std::string_view name) {
    if (headingLevel(name) > 0) {
        return true;
    }
    static constexpr std::string_view kTags[] = {
        "p",    "pre",    "blockquote", "ul",     "ol",      "li",     "table",
        "thead", "tbody", "tfoot",     "tr",     "td",      "th",     "div",
        "section", "article", "header", "footer", "nav",    "aside",  "main",
        "figure", "figcaption", "address", "dl", "dt",      "dd",     "details",
        "summary", "center", "form",   "fieldset", "legend", "hr",    "body",
        "html",
    };
    for (std::string_view t : kTags) {
        if (name == t) {
            return true;
        }
    }
    return false;
}

bool isOtherBlockTag(std::string_view name) {
    static constexpr std::string_view kTags[] = {
        "div",      "section", "article", "header",   "footer", "nav",   "aside",
        "main",     "figure",  "figcaption", "address", "dl",  "dt",    "dd",
        "details",  "summary", "center",  "form",     "fieldset", "legend",
    };
    for (std::string_view t : kTags) {
        if (name == t) {
            return true;
        }
    }
    return false;
}

void normalizeTagName(std::string_view in, std::string& out) {
    out.clear();
    out.reserve(in.size());
    for (char c : in) {
        out += lowerAsciiChar(c);
    }
}

// Parses a start tag beginning at html[pos] == '<'. Returns the position after
// the closing '>' or npos when the tag is malformed (caller treats '<' as text).
size_t parseStartTag(std::string_view html, size_t pos, Tag& tag) {
    const size_t n = html.size();
    size_t i = pos + 1;
    const size_t nameStart = i;
    while (i < n && (isAsciiAlpha(html[i]) || isAsciiDigit(html[i]) || html[i] == '-' ||
                     html[i] == ':' || html[i] == '_')) {
        ++i;
    }
    if (i == nameStart) {
        return std::string_view::npos;
    }
    normalizeTagName(html.substr(nameStart, i - nameStart), tag.name);
    tag.attrs.clear();
    tag.selfClosing = false;

    while (i < n) {
        while (i < n && isSpaceChar(html[i])) {
            ++i;
        }
        if (i >= n) {
            return std::string_view::npos;
        }
        if (html[i] == '>') {
            return i + 1;
        }
        if (html[i] == '/' && i + 1 < n && html[i + 1] == '>') {
            tag.selfClosing = true;
            return i + 2;
        }
        if (html[i] == '/') {
            ++i;
            continue;
        }
        const size_t attrStart = i;
        while (i < n && !isSpaceChar(html[i]) && html[i] != '=' && html[i] != '>' &&
               html[i] != '/') {
            ++i;
        }
        if (i == attrStart) {
            ++i;
            continue;
        }
        Attr attr;
        normalizeTagName(html.substr(attrStart, i - attrStart), attr.name);
        while (i < n && isSpaceChar(html[i])) {
            ++i;
        }
        if (i < n && html[i] == '=') {
            ++i;
            while (i < n && isSpaceChar(html[i])) {
                ++i;
            }
            if (i < n && (html[i] == '"' || html[i] == '\'')) {
                const char quote = html[i++];
                const size_t valueStart = i;
                while (i < n && html[i] != quote) {
                    ++i;
                }
                decodeEntities(html.substr(valueStart, i - valueStart), attr.value);
                if (i < n) {
                    ++i;
                }
            } else {
                const size_t valueStart = i;
                while (i < n && !isSpaceChar(html[i]) && html[i] != '>') {
                    ++i;
                }
                decodeEntities(html.substr(valueStart, i - valueStart), attr.value);
            }
        }
        tag.attrs.push_back(std::move(attr));
    }
    return std::string_view::npos;
}

// Parses an end tag beginning at html[pos] == '<' with html[pos + 1] == '/'.
// Returns the position after '>' or npos when malformed.
size_t parseEndTag(std::string_view html, size_t pos, std::string& name) {
    const size_t n = html.size();
    size_t i = pos + 2;
    while (i < n && isSpaceChar(html[i])) {
        ++i;
    }
    const size_t nameStart = i;
    while (i < n && (isAsciiAlpha(html[i]) || isAsciiDigit(html[i]) || html[i] == '-' ||
                     html[i] == ':' || html[i] == '_')) {
        ++i;
    }
    if (i == nameStart) {
        return std::string_view::npos;
    }
    normalizeTagName(html.substr(nameStart, i - nameStart), name);
    while (i < n && html[i] != '>') {
        ++i;
    }
    if (i >= n) {
        return std::string_view::npos;
    }
    return i + 1;
}

// Escapes Markdown-significant characters in plain text.
std::string escapeMarkdown(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
        case '\\':
        case '*':
        case '_':
        case '`':
        case '[':
        case ']':
        case '<':
        case '>':
            out += '\\';
            out += c;
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

// Collapses whitespace runs to single spaces; leading/trailing whitespace
// becomes one space each (callers decide whether to keep it).
std::string collapseWhitespace(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    bool pending = false;
    bool any = false;
    for (char c : s) {
        if (isSpaceChar(c)) {
            pending = true;
        } else {
            if (pending) {
                out += ' ';
                pending = false;
            }
            out += c;
            any = true;
        }
    }
    if (!any) {
        return s.empty() ? std::string() : std::string(" ");
    }
    if (pending) {
        out += ' ';
    }
    return out;
}

// Rejects scripts and other active URLs; returns an empty string when unsafe.
std::string sanitizeUrl(std::string_view url) {
    const std::string_view trimmed = trimView(url);
    if (trimmed.empty()) {
        return {};
    }
    for (std::string_view scheme : {"javascript:", "vbscript:", "data:"}) {
        if (startsWithNoCase(trimmed, scheme)) {
            return {};
        }
    }
    return std::string(trimmed);
}

// Percent-encodes characters that would break a Markdown link destination.
std::string escapeUrl(std::string_view url) {
    std::string out;
    out.reserve(url.size() + 8);
    for (unsigned char c : url) {
        switch (c) {
        case ' ':
        case '\t':
        case '\n':
        case '\r':
            out += "%20";
            break;
        case '(':
            out += "%28";
            break;
        case ')':
            out += "%29";
            break;
        case '<':
            out += "%3C";
            break;
        case '>':
            out += "%3E";
            break;
        default:
            out += static_cast<char>(c);
            break;
        }
    }
    return out;
}

// Indents every non-empty line of `text` by `indent`.
std::string indentLines(std::string_view text, std::string_view indent) {
    std::string out;
    size_t pos = 0;
    bool first = true;
    while (true) {
        const size_t nl = text.find('\n', pos);
        const std::string_view line =
            text.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        if (!first) {
            out += '\n';
        }
        if (!line.empty()) {
            out += indent;
            out += line;
        }
        first = false;
        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }
    return out;
}

// Finalizes inline text for paragraphs and list items: <br> becomes a
// two-trailing-spaces hard break and stray whitespace is trimmed.
std::string finalizeHardBreaks(const std::string& md, bool preserveLeading) {
    std::string out;
    out.reserve(md.size() + 8);
    bool skipSpace = false;
    for (char c : md) {
        if (c == kBreakMark) {
            while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) {
                out.pop_back();
            }
            out += "  \n";
            skipSpace = true;
        } else if (skipSpace && (c == ' ' || c == '\t')) {
            // drop spaces directly after a hard break
        } else {
            skipSpace = false;
            out += c;
        }
    }
    while (!out.empty() && isSpaceChar(out.back())) {
        out.pop_back();
    }
    if (!preserveLeading) {
        size_t begin = 0;
        while (begin < out.size() && isSpaceChar(out[begin])) {
            ++begin;
        }
        out.erase(0, begin);
    }
    return out;
}

std::string finalizeHeadingText(const std::string& md) {
    std::string out;
    out.reserve(md.size() + 4);
    for (char c : md) {
        if (c == kBreakMark) {
            if (!out.empty() && out.back() != ' ') {
                out += ' ';
            }
        } else {
            out += c;
        }
    }
    std::string collapsed;
    collapsed.reserve(out.size());
    for (char c : out) {
        if (c == ' ' && !collapsed.empty() && collapsed.back() == ' ') {
            continue;
        }
        collapsed += c;
    }
    return trimCopy(collapsed);
}

// Renders a <pre> body as a 4-space indented code block (§11 PageDown
// semantics: indented code, not a fence).
std::string renderPre(const std::string& md) {
    std::string text = normalizeNewlines(md);
    if (!text.empty() && text.front() == '\n') {
        text.erase(0, 1);
    }
    while (!text.empty() && isSpaceChar(text.back())) {
        text.pop_back();
    }
    if (text.empty()) {
        return {};
    }
    std::string out;
    size_t pos = 0;
    bool first = true;
    while (true) {
        const size_t nl = text.find('\n', pos);
        const std::string_view line =
            std::string_view(text)
                .substr(pos, nl == std::string::npos ? std::string::npos
                                                     : nl - pos);
        if (!first) {
            out += '\n';
        }
        if (!line.empty()) {
            out += "    ";
            out += line;
        }
        first = false;
        if (nl == std::string::npos) {
            break;
        }
        pos = nl + 1;
    }
    return out;
}

std::string prefixQuote(const std::string& md) {
    std::string out;
    size_t pos = 0;
    bool first = true;
    while (true) {
        const size_t nl = md.find('\n', pos);
        const std::string_view line =
            std::string_view(md)
                .substr(pos, nl == std::string::npos ? std::string::npos
                                                     : nl - pos);
        if (!first) {
            out += '\n';
        }
        if (line.empty()) {
            out += '>';
        } else {
            out += "> ";
            out += line;
        }
        first = false;
        if (nl == std::string::npos) {
            break;
        }
        pos = nl + 1;
    }
    return out;
}

std::string finalizeCell(const std::string& md) {
    std::string step;
    step.reserve(md.size());
    bool skipSpace = false;
    for (char c : md) {
        if (c == kBreakMark) {
            while (!step.empty() && (step.back() == ' ' || step.back() == '\t')) {
                step.pop_back();
            }
            step += '\n';
            skipSpace = true;
        } else if (skipSpace && (c == ' ' || c == '\t')) {
            // drop spaces directly after a break
        } else {
            skipSpace = false;
            step += c;
        }
    }
    while (!step.empty() && isSpaceChar(step.back())) {
        step.pop_back();
    }
    size_t begin = 0;
    while (begin < step.size() && isSpaceChar(step[begin])) {
        ++begin;
    }
    std::string out;
    out.reserve(step.size() + 8);
    for (size_t i = begin; i < step.size(); ++i) {
        const char c = step[i];
        if (c == '\n') {
            while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) {
                out.pop_back();
            }
            out += "<br>";
        } else if (c == '|') {
            out += "\\|";
        } else {
            out += c;
        }
    }
    return out;
}

std::string renderItem(const ListItemData& item) {
    std::string out = item.marker;
    bool first = true;
    size_t pos = 0;
    while (true) {
        const size_t nl = item.text.find('\n', pos);
        const std::string_view line = std::string_view(item.text)
                                          .substr(pos, nl == std::string::npos ? std::string::npos
                                                                               : nl - pos);
        if (!first) {
            out += '\n';
            out += std::string(item.marker.size(), ' ');
        }
        out += line;
        first = false;
        if (nl == std::string::npos) {
            break;
        }
        pos = nl + 1;
    }
    for (const NestedBlock& nested : item.nested) {
        if (nested.isList) {
            out += '\n';
            out += indentLines(nested.text, "    ");
        } else {
            out += "\n\n";
            out += indentLines(nested.text, "    ");
        }
    }
    return out;
}

std::string renderList(const Frame& list) {
    std::string out;
    bool first = true;
    for (const ListItemData& item : list.items) {
        if (!first) {
            out += '\n';
        }
        out += renderItem(item);
        first = false;
    }
    return out;
}

std::string renderTable(const Frame& table) {
    if (table.rows.empty()) {
        return {};
    }
    size_t ncols = 0;
    for (const std::vector<std::string>& row : table.rows) {
        ncols = std::max(ncols, row.size());
    }
    if (ncols == 0) {
        return {};
    }
    const auto cellAt = [](const std::vector<std::string>& row, size_t i) -> std::string_view {
        return i < row.size() ? std::string_view(row[i]) : std::string_view();
    };
    std::string out;
    const auto appendRow = [&](const std::vector<std::string>& row) {
        out += '|';
        for (size_t i = 0; i < ncols; ++i) {
            out += ' ';
            out += cellAt(row, i);
            out += " |";
        }
    };
    appendRow(table.rows[0]);
    out += '\n';
    out += '|';
    for (size_t i = 0; i < ncols; ++i) {
        out += " --- |";
    }
    for (size_t r = 1; r < table.rows.size(); ++r) {
        out += '\n';
        appendRow(table.rows[r]);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Converter (streaming tokenizer + block-frame stack)
// ---------------------------------------------------------------------------

class Converter {
public:
    std::string run(std::string_view html) {
        m_frames.clear();
        m_styles.clear();
        m_skipTag.clear();
        m_skipDepth = 0;
        Frame root;
        root.kind = FrameKind::Root;
        m_frames.push_back(std::move(root));

        const size_t n = html.size();
        size_t i = 0;
        while (i < n) {
            const char c = html[i];
            if (c == '<') {
                if (i + 3 < n && html.substr(i, 4) == "<!--") {
                    const size_t end = html.find("-->", i + 4);
                    i = (end == std::string_view::npos) ? n : end + 3;
                    continue;
                }
                if (i + 1 < n && (html[i + 1] == '!' || html[i + 1] == '?')) {
                    const size_t end = html.find('>', i + 2);
                    i = (end == std::string_view::npos) ? n : end + 1;
                    continue;
                }
                if (i + 1 < n && html[i + 1] == '/') {
                    std::string name;
                    const size_t next = parseEndTag(html, i, name);
                    if (next == std::string_view::npos) {
                        appendText(html.substr(i, 1));
                        ++i;
                        continue;
                    }
                    handleEndTag(name);
                    i = next;
                    continue;
                }
                if (i + 1 < n && isAsciiAlpha(html[i + 1])) {
                    Tag tag;
                    const size_t next = parseStartTag(html, i, tag);
                    if (next == std::string_view::npos) {
                        appendText(html.substr(i, 1));
                        ++i;
                        continue;
                    }
                    handleStartTag(tag);
                    i = next;
                    continue;
                }
                appendText(html.substr(i, 1));
                ++i;
                continue;
            }
            if (c == '&') {
                std::string decoded;
                const size_t consumed = decodeEntityAt(html, i, decoded);
                if (consumed > 0) {
                    appendText(decoded);
                    i += consumed;
                    continue;
                }
                appendText(html.substr(i, 1));
                ++i;
                continue;
            }
            size_t j = i;
            while (j < n && html[j] != '<' && html[j] != '&') {
                ++j;
            }
            appendText(html.substr(i, j - i));
            i = j;
        }

        while (m_frames.size() > 1) {
            closeTopFrame();
        }
        std::string result = m_frames.front().md;
        while (!result.empty() && isSpaceChar(result.back())) {
            result.pop_back();
        }
        // NOTE: leading whitespace is NOT trimmed — it is the 4-space indent
        // of a leading code block when the fragment starts with <pre>.
        return result;
    }

private:
    std::deque<Frame> m_frames;
    std::vector<Style> m_styles;
    std::string m_skipTag;
    int m_skipDepth = 0;

    Frame& top() { return m_frames.back(); }

    Frame& pushFrame(FrameKind kind) {
        Frame f;
        f.kind = kind;
        m_frames.push_back(std::move(f));
        return m_frames.back();
    }

    bool inPre() const { return m_frames.back().kind == FrameKind::Pre; }

    bool inInlineCode() const {
        return !m_styles.empty() && m_styles.back().kind == StyleKind::Code;
    }

    void closeAllStyles() {
        while (!m_styles.empty()) {
            closeTopStyle();
        }
    }

    // -- inline styles ------------------------------------------------------

    void beginStyle(StyleKind kind, std::string_view open, std::string_view close) {
        Frame* target = inlineTarget(true);
        if (target == nullptr) {
            return;
        }
        Style st;
        st.kind = kind;
        st.open = open;
        st.close = close;
        st.target = &target->md;
        st.contentStart = target->md.size();
        st.opened = false;
        m_styles.push_back(std::move(st));
    }

    void flushPendingStyles() {
        for (Style& st : m_styles) {
            if (!st.opened) {
                st.target->append(st.open);
                st.contentStart = st.target->size();
                st.opened = true;
            }
        }
    }

    void closeInlineCode(const Style& st) {
        std::string& t = *st.target;
        const size_t start = std::min(st.contentStart, t.size());
        std::string content = t.substr(start);
        t.resize(start);
        content = collapseWhitespace(content);
        while (!content.empty() && content.front() == ' ') {
            content.erase(content.begin());
        }
        while (!content.empty() && content.back() == ' ') {
            content.pop_back();
        }
        if (content.empty()) {
            return;
        }
        const bool hasBacktick = content.find('`') != std::string::npos;
        const std::string fence = hasBacktick ? "``" : "`";
        const bool pad = content.front() == '`' || content.back() == '`';
        t += fence;
        if (pad) {
            t += ' ';
        }
        t += content;
        if (pad) {
            t += ' ';
        }
        t += fence;
    }

    void closeTopStyle() {
        if (m_styles.empty()) {
            return;
        }
        Style st = std::move(m_styles.back());
        m_styles.pop_back();
        if (st.target == nullptr) {
            return;
        }
        std::string& t = *st.target;
        if (st.kind == StyleKind::Code) {
            closeInlineCode(st);
            return;
        }
        if (!st.opened) {
            return;
        }
        size_t trim = t.size();
        while (trim > st.contentStart && (t[trim - 1] == ' ' || t[trim - 1] == '\t')) {
            --trim;
        }
        // Content that is only <br> marks or whitespace counts as empty.
        bool hasContent = false;
        for (size_t i = st.contentStart; i < trim; ++i) {
            const char c = t[i];
            if (c != kBreakMark && c != ' ' && c != '\t' && c != '\n') {
                hasContent = true;
                break;
            }
        }
        const std::string trailing = t.substr(trim);
        if (!hasContent) {
            // Drop the opening marker and everything after it; keep at most
            // one space where the element was.
            t.resize(st.contentStart - st.open.size());
            if (!trailing.empty() && !t.empty() && t.back() != ' ' && t.back() != '\n' &&
                t.back() != kBreakMark && t.back() != '(') {
                t += ' ';
            }
            return;
        }
        t.resize(trim);
        t += st.close;
        t += trailing;
    }

    // Finds the nearest style of `kind` (closing nested styles above it) and
    // closes it. Unknown closes are ignored.
    void endStyle(StyleKind kind) {
        for (size_t i = m_styles.size(); i-- > 0;) {
            if (m_styles[i].kind == kind) {
                while (m_styles.size() > i + 1) {
                    closeTopStyle();
                }
                closeTopStyle();
                return;
            }
        }
    }

    // -- block helpers ------------------------------------------------------

    // Returns the inline-accepting frame for text; containers get an implicit
    // paragraph; table/list containers return nullptr (stray text is dropped).
    Frame* inlineTarget(bool create) {
        Frame& t = m_frames.back();
        switch (t.kind) {
        case FrameKind::Paragraph:
        case FrameKind::Heading:
        case FrameKind::ListItem:
        case FrameKind::TableCell:
        case FrameKind::Pre:
            return &t;
        case FrameKind::Root:
        case FrameKind::Other:
        case FrameKind::Blockquote:
            if (!create) {
                return nullptr;
            }
            return &pushFrame(FrameKind::Paragraph);
        default:
            return nullptr;
        }
    }

    void appendBlock(Frame& parent, std::string block, bool isList) {
        while (!block.empty() && isSpaceChar(block.back())) {
            block.pop_back();
        }
        if (block.empty()) {
            return;
        }
        switch (parent.kind) {
        case FrameKind::Root:
        case FrameKind::Other:
        case FrameKind::Blockquote:
            if (!parent.md.empty()) {
                parent.md += "\n\n";
            }
            parent.md += block;
            break;
        case FrameKind::ListItem:
            if (isList) {
                parent.nested.push_back({true, std::move(block)});
            } else if (parent.md.empty() && parent.nested.empty()) {
                parent.md = std::move(block);
                parent.mdFromBlock = true;
            } else {
                parent.nested.push_back({false, std::move(block)});
            }
            break;
        case FrameKind::TableCell:
            if (!parent.md.empty()) {
                parent.md += '\n';
            }
            parent.md += block;
            break;
        default:
            // List/Table/TableRow/Paragraph/Heading/Pre: blocks do not nest here.
            break;
        }
    }

    void closeNearest(FrameKind kind) {
        for (size_t i = m_frames.size(); i-- > 0;) {
            if (m_frames[i].kind == kind) {
                while (m_frames.size() > i + 1) {
                    closeTopFrame();
                }
                closeTopFrame();
                return;
            }
        }
    }

    void closeTopFrame() {
        closeAllStyles();
        Frame f = std::move(m_frames.back());
        m_frames.pop_back();
        appendFinished(std::move(f));
    }

    void appendFinished(Frame&& f) {
        switch (f.kind) {
        case FrameKind::Paragraph: {
            appendBlock(top(), finalizeHardBreaks(f.md, false), false);
            break;
        }
        case FrameKind::Heading: {
            const std::string text = finalizeHeadingText(f.md);
            if (!text.empty()) {
                appendBlock(top(), std::string(static_cast<size_t>(f.level), '#') + " " + text,
                            false);
            }
            break;
        }
        case FrameKind::Pre: {
            std::string block = renderPre(f.md);
            if (!block.empty()) {
                appendBlock(top(), std::move(block), false);
            }
            break;
        }
        case FrameKind::Blockquote: {
            if (!f.md.empty()) {
                appendBlock(top(), prefixQuote(f.md), false);
            }
            break;
        }
        case FrameKind::List: {
            std::string block = renderList(f);
            if (!block.empty()) {
                appendBlock(top(), std::move(block), true);
            }
            break;
        }
        case FrameKind::ListItem: {
            const std::string text = finalizeHardBreaks(f.md, f.mdFromBlock);
            Frame& parent = top();
            if (parent.kind == FrameKind::List) {
                if (text.empty() && f.nested.empty()) {
                    break;
                }
                ListItemData item;
                item.marker =
                    parent.ordered ? std::to_string(parent.nextNumber++) + ". " : "- ";
                item.text = text;
                item.nested = std::move(f.nested);
                parent.items.push_back(std::move(item));
            } else {
                appendBlock(parent, text, false);
            }
            break;
        }
        case FrameKind::TableRow: {
            Frame& parent = top();
            if (parent.kind == FrameKind::Table && !f.cells.empty()) {
                parent.rows.push_back(std::move(f.cells));
            }
            break;
        }
        case FrameKind::TableCell: {
            Frame& parent = top();
            if (parent.kind == FrameKind::TableRow) {
                parent.cells.push_back(finalizeCell(f.md));
            }
            break;
        }
        case FrameKind::Table: {
            std::string block = renderTable(f);
            if (!block.empty()) {
                appendBlock(top(), std::move(block), false);
            }
            break;
        }
        case FrameKind::Other: {
            appendBlock(top(), std::move(f.md), false);
            break;
        }
        case FrameKind::Root:
            break;
        }
    }

    // Closes an open paragraph/heading before a new block-level element starts.
    void closeInlineBlockIfNeeded() {
        if (top().kind == FrameKind::Paragraph || top().kind == FrameKind::Heading) {
            closeTopFrame();
        }
    }

    // -- text ---------------------------------------------------------------

    void appendPreText(std::string& md, std::string_view raw) {
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\r') {
                if (i + 1 < raw.size() && raw[i + 1] == '\n') {
                    ++i;
                }
                md += '\n';
            } else {
                md += raw[i];
            }
        }
    }

    void appendText(std::string_view raw) {
        if (raw.empty() || !m_skipTag.empty()) {
            return;
        }
        Frame& current = m_frames.back();
        if (current.kind == FrameKind::Pre) {
            appendPreText(current.md, raw);
            return;
        }
        if (current.kind == FrameKind::Root || current.kind == FrameKind::Other ||
            current.kind == FrameKind::Blockquote || current.kind == FrameKind::List ||
            current.kind == FrameKind::Table || current.kind == FrameKind::TableRow) {
            if (isAllWhitespace(raw)) {
                return;
            }
        }
        Frame* target = inlineTarget(true);
        if (target == nullptr) {
            return;
        }
        if (inInlineCode()) {
            flushPendingStyles();
            target->md.append(raw.data(), raw.size());
            return;
        }

        const std::string text = collapseWhitespace(raw);
        if (text.empty()) {
            return;
        }
        if (text == " ") {
            bool hasPending = false;
            for (const Style& st : m_styles) {
                if (!st.opened) {
                    hasPending = true;
                    break;
                }
            }
            if (hasPending) {
                flushPendingStyles();
                target->md += ' ';
            } else if (!target->md.empty() && target->md.back() != ' ' &&
                       target->md.back() != '\n' && target->md.back() != kBreakMark) {
                target->md += ' ';
            }
            return;
        }

        const bool leadSpace = text.front() == ' ';
        const bool trailSpace = text.back() == ' ';
        std::string core = text;
        if (leadSpace) {
            core.erase(core.begin());
        }
        if (trailSpace) {
            core.pop_back();
        }
        if (core.empty()) {
            return;
        }
        if (leadSpace && !target->md.empty() && target->md.back() != ' ' &&
            target->md.back() != '\n' && target->md.back() != kBreakMark &&
            target->md.back() != '(') {
            target->md += ' ';
        }
        flushPendingStyles();
        target->md += escapeMarkdown(core);
        if (trailSpace) {
            target->md += ' ';
        }
    }

    // -- tags ---------------------------------------------------------------

    void handleBr() {
        Frame* target = inlineTarget(false);
        if (target == nullptr) {
            return;
        }
        if (target->kind == FrameKind::Pre) {
            target->md += '\n';
            return;
        }
        if (inInlineCode()) {
            target->md += ' ';
            return;
        }
        flushPendingStyles();
        while (!target->md.empty() && (target->md.back() == ' ' || target->md.back() == '\t')) {
            target->md.pop_back();
        }
        target->md += kBreakMark;
    }

    void handleHr() {
        closeInlineBlockIfNeeded();
        Frame& current = top();
        if (current.kind == FrameKind::Root || current.kind == FrameKind::Other ||
            current.kind == FrameKind::Blockquote || current.kind == FrameKind::ListItem) {
            appendBlock(current, "----------", false);
        }
    }

    void handleLink(const Tag& tag) {
        const std::string* href = findAttr(tag, "href");
        if (href == nullptr) {
            return;
        }
        const std::string url = sanitizeUrl(*href);
        if (url.empty()) {
            return;
        }
        beginStyle(StyleKind::Link, "[", "](" + escapeUrl(url) + ")");
    }

    void handleImg(const Tag& tag) {
        const std::string* srcAttr = findAttr(tag, "src");
        std::string src;
        if (srcAttr != nullptr) {
            src = sanitizeUrl(*srcAttr);
        }
        std::string alt;
        if (const std::string* altAttr = findAttr(tag, "alt")) {
            alt = escapeMarkdown(trimCopy(collapseWhitespace(*altAttr)));
        }
        if (src.empty()) {
            if (!alt.empty()) {
                appendText(alt);
            }
            return;
        }
        Frame* target = inlineTarget(true);
        if (target == nullptr) {
            return;
        }
        flushPendingStyles();
        target->md += "![";
        target->md += alt;
        target->md += "](";
        target->md += escapeUrl(src);
        target->md += ')';
    }

    void handleLiStart() {
        if (top().kind == FrameKind::Paragraph || top().kind == FrameKind::Heading) {
            closeTopFrame();
        }
        if (top().kind == FrameKind::ListItem) {
            closeTopFrame();
        }
        if (top().kind == FrameKind::Table || top().kind == FrameKind::TableRow ||
            top().kind == FrameKind::TableCell) {
            return;
        }
        if (top().kind != FrameKind::List) {
            Frame& list = pushFrame(FrameKind::List);
            list.ordered = false;
            list.nextNumber = 1;
        }
        pushFrame(FrameKind::ListItem);
    }

    void handleTrStart() {
        if (top().kind == FrameKind::Paragraph || top().kind == FrameKind::Heading) {
            closeTopFrame();
        }
        while (top().kind == FrameKind::TableCell || top().kind == FrameKind::TableRow) {
            closeTopFrame();
        }
        if (top().kind == FrameKind::Table) {
            pushFrame(FrameKind::TableRow);
            return;
        }
        if (top().kind == FrameKind::Root || top().kind == FrameKind::Other ||
            top().kind == FrameKind::Blockquote || top().kind == FrameKind::ListItem) {
            pushFrame(FrameKind::Table);
            pushFrame(FrameKind::TableRow);
        }
    }

    void handleCellStart() {
        if (top().kind == FrameKind::Paragraph || top().kind == FrameKind::Heading) {
            closeTopFrame();
        }
        while (top().kind == FrameKind::TableCell) {
            closeTopFrame();
        }
        if (top().kind == FrameKind::TableRow) {
            pushFrame(FrameKind::TableCell);
            return;
        }
        if (top().kind == FrameKind::Table) {
            pushFrame(FrameKind::TableRow);
            pushFrame(FrameKind::TableCell);
        }
    }

    void handleStartTag(const Tag& tag) {
        const std::string& name = tag.name;
        if (!m_skipTag.empty()) {
            if (name == m_skipTag) {
                ++m_skipDepth;
            }
            return;
        }
        if (isDropVoidTag(name)) {
            return;
        }
        if (isDropContentTag(name)) {
            if (!tag.selfClosing) {
                m_skipTag = name;
                m_skipDepth = 1;
            }
            return;
        }
        if (inPre()) {
            if (name == "br") {
                top().md += '\n';
            }
            return;
        }
        if (name == "br") {
            handleBr();
            return;
        }
        if (inInlineCode() && !isBlockTag(name)) {
            return;
        }
        if (isBlockTag(name)) {
            closeAllStyles();
        }

        if (name == "p") {
            closeInlineBlockIfNeeded();
            pushFrame(FrameKind::Paragraph);
            return;
        }
        const int level = headingLevel(name);
        if (level > 0) {
            closeInlineBlockIfNeeded();
            Frame& heading = pushFrame(FrameKind::Heading);
            heading.level = level;
            return;
        }
        if (name == "pre") {
            closeInlineBlockIfNeeded();
            pushFrame(FrameKind::Pre);
            return;
        }
        if (name == "blockquote") {
            closeInlineBlockIfNeeded();
            pushFrame(FrameKind::Blockquote);
            return;
        }
        if (name == "ul" || name == "ol") {
            closeInlineBlockIfNeeded();
            Frame& list = pushFrame(FrameKind::List);
            list.ordered = (name == "ol");
            list.nextNumber = 1;
            if (list.ordered) {
                if (const std::string* startAttr = findAttr(tag, "start")) {
                    size_t parsed = 0;
                    if (parseOffset(*startAttr, parsed) && parsed <= 1000000 &&
                        parsed >= 1) {
                        list.nextNumber = static_cast<int>(parsed);
                    }
                }
            }
            return;
        }
        if (name == "li") {
            handleLiStart();
            return;
        }
        if (name == "table") {
            closeInlineBlockIfNeeded();
            pushFrame(FrameKind::Table);
            return;
        }
        if (name == "tr") {
            handleTrStart();
            return;
        }
        if (name == "td" || name == "th") {
            handleCellStart();
            return;
        }
        if (name == "hr") {
            handleHr();
            return;
        }
        if (name == "img") {
            handleImg(tag);
            return;
        }
        if (name == "a") {
            handleLink(tag);
            return;
        }
        if (name == "strong" || name == "b") {
            beginStyle(StyleKind::Bold, "**", "**");
            return;
        }
        if (name == "em" || name == "i") {
            beginStyle(StyleKind::Italic, "*", "*");
            return;
        }
        if (name == "code" || name == "kbd" || name == "samp" || name == "tt" || name == "var") {
            beginStyle(StyleKind::Code, "", "");
            return;
        }
        if (name == "del" || name == "s" || name == "strike") {
            beginStyle(StyleKind::Strike, "~~", "~~");
            return;
        }
        if (name == "body" || name == "html") {
            return;
        }
        if (isOtherBlockTag(name)) {
            closeInlineBlockIfNeeded();
            pushFrame(FrameKind::Other);
            return;
        }
        // Everything else (span, font, u, sub, sup, mark, unknown) is a
        // transparent inline wrapper: its text is kept, its formatting dropped.
    }

    void handleEndTag(const std::string& name) {
        if (!m_skipTag.empty()) {
            if (name == m_skipTag) {
                --m_skipDepth;
                if (m_skipDepth <= 0) {
                    m_skipTag.clear();
                    m_skipDepth = 0;
                }
            }
            return;
        }
        if (inPre()) {
            if (name == "pre") {
                closeNearest(FrameKind::Pre);
            }
            return;
        }
        if (name == "b" || name == "strong") {
            endStyle(StyleKind::Bold);
            return;
        }
        if (name == "i" || name == "em") {
            endStyle(StyleKind::Italic);
            return;
        }
        if (name == "code" || name == "kbd" || name == "samp" || name == "tt" || name == "var") {
            endStyle(StyleKind::Code);
            return;
        }
        if (name == "a") {
            endStyle(StyleKind::Link);
            return;
        }
        if (name == "del" || name == "s" || name == "strike") {
            endStyle(StyleKind::Strike);
            return;
        }
        if (!isBlockTag(name)) {
            return;
        }
        closeAllStyles();
        if (name == "p") {
            closeNearest(FrameKind::Paragraph);
        } else if (headingLevel(name) > 0) {
            closeNearest(FrameKind::Heading);
        } else if (name == "pre") {
            closeNearest(FrameKind::Pre);
        } else if (name == "blockquote") {
            closeNearest(FrameKind::Blockquote);
        } else if (name == "ul" || name == "ol") {
            closeNearest(FrameKind::List);
        } else if (name == "li") {
            closeNearest(FrameKind::ListItem);
        } else if (name == "table") {
            closeNearest(FrameKind::Table);
        } else if (name == "tr") {
            closeNearest(FrameKind::TableRow);
        } else if (name == "td" || name == "th") {
            closeNearest(FrameKind::TableCell);
        } else if (isOtherBlockTag(name)) {
            closeNearest(FrameKind::Other);
        }
        // body/html and unknown block-ish closes are ignored.
    }
};

} // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

CfHtmlHeader parseCfHtmlHeader(std::string_view raw) {
    CfHtmlHeader h;
    bool startHtmlSet = false;
    bool endHtmlSet = false;
    bool fragStartSet = false;
    bool fragEndSet = false;

    const size_t limit = std::min(raw.size(), static_cast<size_t>(4096));
    size_t pos = 0;
    while (pos < limit) {
        const size_t nl = raw.find('\n', pos);
        const size_t lineEnd =
            (nl == std::string_view::npos || nl > limit) ? limit : nl;
        std::string_view line = raw.substr(pos, lineEnd - pos);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        line = trimView(line);
        if (line.empty() || line.front() == '<') {
            break;
        }
        const size_t colon = line.find(':');
        if (colon == std::string_view::npos) {
            if (startsWithNoCase(line, "charset=")) {
                std::string cs;
                if (extractCharsetValue(line, cs)) {
                    h.charset = cs;
                }
            }
        } else {
            const std::string key = toLower(trimView(line.substr(0, colon)));
            const std::string_view value = trimView(line.substr(colon + 1));
            if (key == "version") {
                h.valid = true;
            } else if (key == "starthtml") {
                if (parseOffset(value, h.startHtml)) {
                    startHtmlSet = true;
                }
            } else if (key == "endhtml") {
                if (parseOffset(value, h.endHtml)) {
                    endHtmlSet = true;
                }
            } else if (key == "startfragment") {
                if (parseOffset(value, h.startFragment)) {
                    fragStartSet = true;
                }
            } else if (key == "endfragment") {
                if (parseOffset(value, h.endFragment)) {
                    fragEndSet = true;
                }
            } else if (key == "charset") {
                std::string cs;
                if (extractCharsetValue(line, cs)) {
                    h.charset = cs;
                } else {
                    const std::string lower = toLower(trimCopy(value));
                    if (!lower.empty()) {
                        h.charset = lower;
                    }
                }
            } else if (key == "content-type") {
                std::string cs;
                if (extractCharsetValue(line, cs)) {
                    h.charset = cs;
                }
            }
        }
        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }

    h.hasHtml = startHtmlSet && endHtmlSet && h.startHtml <= h.endHtml;
    h.hasFragment = fragStartSet && fragEndSet && h.startFragment <= h.endFragment;
    return h;
}

std::string detectCharsetFromHtml(std::string_view html) {
    const size_t limit = std::min(html.size(), static_cast<size_t>(8192));
    const std::string lower = toLower(html.substr(0, limit));
    size_t pos = 0;
    while ((pos = lower.find("<meta", pos)) != std::string::npos) {
        size_t end = lower.find('>', pos);
        if (end == std::string::npos) {
            end = lower.size();
        }
        std::string cs;
        if (extractCharsetValue(std::string_view(lower).substr(pos, end - pos), cs)) {
            return cs;
        }
        pos = end + 1;
    }
    return {};
}

CfHtmlFragment extractCfHtmlFragment(std::string_view raw) {
    CfHtmlFragment f;
    const CfHtmlHeader h = parseCfHtmlHeader(raw);
    f.charset = h.charset;

    std::string_view htmlRegion;
    if (h.hasHtml && h.startHtml < raw.size()) {
        const size_t end = std::min(h.endHtml, raw.size());
        if (end > h.startHtml) {
            htmlRegion = raw.substr(h.startHtml, end - h.startHtml);
        }
    }

    const auto stripMarkers = [](std::string_view v) -> std::string_view {
        constexpr std::string_view kStart = "<!--StartFragment-->";
        constexpr std::string_view kEnd = "<!--EndFragment-->";
        if (v.size() >= kStart.size() && v.substr(0, kStart.size()) == kStart) {
            v.remove_prefix(kStart.size());
        }
        if (v.size() >= kEnd.size() && v.substr(v.size() - kEnd.size()) == kEnd) {
            v.remove_suffix(kEnd.size());
        }
        return v;
    };

    // 1. StartFragment/EndFragment byte offsets (the normal Chromium/Word case).
    if (h.hasFragment && h.startFragment < raw.size()) {
        const size_t end = std::min(h.endFragment, raw.size());
        if (end > h.startFragment) {
            f.bytes = stripMarkers(raw.substr(h.startFragment, end - h.startFragment));
            f.fromFragment = true;
        }
    }
    // 2. Explicit <!--StartFragment--> ... <!--EndFragment--> markers.
    if (f.bytes.empty()) {
        constexpr std::string_view kStart = "<!--StartFragment-->";
        constexpr std::string_view kEnd = "<!--EndFragment-->";
        const size_t sp = raw.find(kStart);
        if (sp != std::string_view::npos) {
            const size_t bodyStart = sp + kStart.size();
            const size_t ep = raw.find(kEnd, bodyStart);
            if (ep != std::string_view::npos && ep > bodyStart) {
                f.bytes = raw.substr(bodyStart, ep - bodyStart);
            }
        }
    }
    // 3. StartHTML/EndHTML document range.
    if (f.bytes.empty() && !htmlRegion.empty()) {
        f.bytes = stripMarkers(htmlRegion);
    }
    // 4. Header present but offsets invalid/missing: take everything after it.
    if (f.bytes.empty()) {
        if (h.valid) {
            const size_t lt = raw.find('<');
            if (lt != std::string_view::npos) {
                f.bytes = stripMarkers(raw.substr(lt));
            }
        } else {
            f.bytes = raw;
        }
    }

    // UTF-8 BOM at the start of the fragment: strip it (it is not content).
    if (f.bytes.size() >= 3 && static_cast<unsigned char>(f.bytes[0]) == 0xEF &&
        static_cast<unsigned char>(f.bytes[1]) == 0xBB &&
        static_cast<unsigned char>(f.bytes[2]) == 0xBF) {
        f.bytes.remove_prefix(3);
    }

    if (f.charset.empty()) {
        const std::string_view region = !htmlRegion.empty() ? htmlRegion : raw;
        f.charset = detectCharsetFromHtml(region);
        if (f.charset.empty()) {
            f.charset = detectCharsetFromHtml(f.bytes);
        }
    }
    return f;
}

std::string htmlToMarkdown(std::string_view html) {
    if (html.empty()) {
        return {};
    }
    Converter converter;
    return converter.run(html);
}

std::string withLineEndings(std::string_view text, std::string_view eol) {
    std::string out;
    out.reserve(text.size() + text.size() / 16 + 8);
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            out += eol;
        } else if (c == '\n') {
            out += eol;
        } else {
            out += c;
        }
    }
    return out;
}

} // namespace mn::edit
