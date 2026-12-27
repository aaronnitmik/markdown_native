#include "render/export_html.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace mn::render {
namespace {

// MDN: minimal JSON reader for the exportHtml message. The HTML payload is an
// arbitrary escaped JSON string (quotes, newlines, tabs, Unicode escapes), so
// plain substring search is not enough — the protocol already carries full
// markup (task lists, tables, code blocks with quotes).
struct Cursor {
    const std::string& text;
    size_t pos = 0;
};

bool isJsonSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

void skipWs(Cursor& c) {
    while (c.pos < c.text.size() && isJsonSpace(c.text[c.pos])) {
        ++c.pos;
    }
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool readHex4(Cursor& c, uint32_t& value) {
    if (c.pos + 4 > c.text.size()) {
        return false;
    }
    value = 0;
    for (int i = 0; i < 4; ++i) {
        const int digit = hexValue(c.text[c.pos + static_cast<size_t>(i)]);
        if (digit < 0) {
            return false;
        }
        value = (value << 4) | static_cast<uint32_t>(digit);
    }
    c.pos += 4;
    return true;
}

void appendUtf8(std::string& out, uint32_t codePoint) {
    if (codePoint <= 0x7F) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
}

// Decodes one JSON string literal at the cursor (opening quote included).
bool parseJsonString(Cursor& c, std::string& out) {
    skipWs(c);
    if (c.pos >= c.text.size() || c.text[c.pos] != '"') {
        return false;
    }
    ++c.pos;
    std::string result;
    while (c.pos < c.text.size()) {
        const unsigned char ch = static_cast<unsigned char>(c.text[c.pos++]);
        if (ch == '"') {
            out = std::move(result);
            return true;
        }
        if (ch < 0x20) {
            return false; // unescaped control character is invalid JSON
        }
        if (ch != '\\') {
            result.push_back(static_cast<char>(ch));
            continue;
        }
        if (c.pos >= c.text.size()) {
            return false;
        }
        const char esc = c.text[c.pos++];
        switch (esc) {
        case '"': result.push_back('"'); break;
        case '\\': result.push_back('\\'); break;
        case '/': result.push_back('/'); break;
        case 'b': result.push_back('\b'); break;
        case 'f': result.push_back('\f'); break;
        case 'n': result.push_back('\n'); break;
        case 'r': result.push_back('\r'); break;
        case 't': result.push_back('\t'); break;
        case 'u': {
            uint32_t codePoint = 0;
            if (!readHex4(c, codePoint)) {
                return false;
            }
            // Combine a valid UTF-16 surrogate pair; a lone surrogate is
            // replaced with U+FFFD (the DOM never emits one, but stay lenient).
            if (codePoint >= 0xD800 && codePoint <= 0xDBFF) {
                if (c.pos + 1 < c.text.size() && c.text[c.pos] == '\\' &&
                    c.text[c.pos + 1] == 'u') {
                    const size_t saved = c.pos;
                    c.pos += 2;
                    uint32_t low = 0;
                    if (readHex4(c, low) && low >= 0xDC00 && low <= 0xDFFF) {
                        codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
                    } else {
                        c.pos = saved;
                        codePoint = 0xFFFD;
                    }
                } else {
                    codePoint = 0xFFFD;
                }
            } else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF) {
                codePoint = 0xFFFD;
            }
            appendUtf8(result, codePoint);
            break;
        }
        default:
            return false;
        }
    }
    return false;
}

// Consumes any JSON value (used for unknown top-level keys).
bool skipValue(Cursor& c, int depth) {
    if (depth > 32) {
        return false;
    }
    skipWs(c);
    if (c.pos >= c.text.size()) {
        return false;
    }
    const char ch = c.text[c.pos];
    if (ch == '"') {
        std::string ignored;
        return parseJsonString(c, ignored);
    }
    if (ch == '{') {
        ++c.pos;
        skipWs(c);
        if (c.pos < c.text.size() && c.text[c.pos] == '}') {
            ++c.pos;
            return true;
        }
        for (;;) {
            std::string key;
            if (!parseJsonString(c, key)) {
                return false;
            }
            skipWs(c);
            if (c.pos >= c.text.size() || c.text[c.pos] != ':') {
                return false;
            }
            ++c.pos;
            if (!skipValue(c, depth + 1)) {
                return false;
            }
            skipWs(c);
            if (c.pos < c.text.size() && c.text[c.pos] == ',') {
                ++c.pos;
                continue;
            }
            if (c.pos < c.text.size() && c.text[c.pos] == '}') {
                ++c.pos;
                return true;
            }
            return false;
        }
    }
    if (ch == '[') {
        ++c.pos;
        skipWs(c);
        if (c.pos < c.text.size() && c.text[c.pos] == ']') {
            ++c.pos;
            return true;
        }
        for (;;) {
            if (!skipValue(c, depth + 1)) {
                return false;
            }
            skipWs(c);
            if (c.pos < c.text.size() && c.text[c.pos] == ',') {
                ++c.pos;
                continue;
            }
            if (c.pos < c.text.size() && c.text[c.pos] == ']') {
                ++c.pos;
                return true;
            }
            return false;
        }
    }
    // Number, true, false, null: a bare token up to the next delimiter.
    const size_t start = c.pos;
    while (c.pos < c.text.size() && c.text[c.pos] != ',' && c.text[c.pos] != '}' &&
           c.text[c.pos] != ']' && !isJsonSpace(c.text[c.pos])) {
        ++c.pos;
    }
    return c.pos > start;
}

bool parseJsonInteger(Cursor& c, int& out) {
    skipWs(c);
    const size_t start = c.pos;
    bool negative = false;
    if (c.pos < c.text.size() && c.text[c.pos] == '-') {
        negative = true;
        ++c.pos;
    }
    int value = 0;
    bool anyDigit = false;
    while (c.pos < c.text.size() && c.text[c.pos] >= '0' && c.text[c.pos] <= '9') {
        anyDigit = true;
        if (value > 100000000) {
            return false;
        }
        value = value * 10 + (c.text[c.pos] - '0');
        ++c.pos;
    }
    if (!anyDigit || c.pos == start + (negative ? 1 : 0)) {
        return false;
    }
    out = negative ? -value : value;
    return true;
}

} // namespace

std::wstring defaultExportName(const std::wstring& bufferPath) {
    if (bufferPath.empty()) {
        return L"Untitled.html";
    }
    std::filesystem::path path(bufferPath);
    if (path.filename().empty()) {
        return L"Untitled.html";
    }
    path.replace_extension(L".html");
    return path.wstring();
}

std::string buildRequestExportJson() {
    return "{\"type\":\"requestExport\",\"v\":1}";
}

bool parseExportHtmlMessage(const std::string& json, std::string& outHtml) {
    Cursor c{json};
    skipWs(c);
    if (c.pos >= json.size() || json[c.pos] != '{') {
        return false;
    }
    ++c.pos;
    skipWs(c);
    if (c.pos < json.size() && json[c.pos] == '}') {
        return false;
    }

    bool sawType = false;
    bool typeOk = false;
    bool sawVersion = false;
    bool versionOk = false;
    bool sawHtml = false;
    std::string html;

    while (c.pos < json.size()) {
        std::string key;
        if (!parseJsonString(c, key)) {
            return false;
        }
        skipWs(c);
        if (c.pos >= json.size() || json[c.pos] != ':') {
            return false;
        }
        ++c.pos;
        if (key == "type") {
            std::string value;
            if (!parseJsonString(c, value)) {
                return false;
            }
            sawType = true;
            typeOk = (value == "exportHtml");
        } else if (key == "v") {
            int value = 0;
            if (!parseJsonInteger(c, value)) {
                return false;
            }
            sawVersion = true;
            versionOk = (value == 1);
        } else if (key == "html") {
            if (!parseJsonString(c, html)) {
                return false;
            }
            sawHtml = true;
        } else if (!skipValue(c, 0)) {
            return false;
        }
        skipWs(c);
        if (c.pos < json.size() && json[c.pos] == ',') {
            ++c.pos;
            continue;
        }
        if (c.pos < json.size() && json[c.pos] == '}') {
            ++c.pos;
            break;
        }
        return false;
    }

    if (!sawType || !typeOk || !sawVersion || !versionOk || !sawHtml) {
        return false;
    }
    outHtml = std::move(html);
    return true;
}

bool writeExportFile(const std::wstring& path, const std::string& html) {
    std::ofstream out(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(html.data(), static_cast<std::streamsize>(html.size()));
    out.flush();
    return out.good();
}

} // namespace mn::render
