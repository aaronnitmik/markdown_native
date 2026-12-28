// MarkdownNative — taskToggle message parser (roadmap M4, backlog P1.10).
//
// The JS core posts {"type":"taskToggle","v":1,"offset":N,"checked":bool}
// when the user clicks a task-list checkbox in the preview; the offset is
// the UTF-8 byte position of the '[' of the "[ ]"/"[x]" marker in the
// SOURCE coordinates of the editor buffer. The parser is a hand-rolled
// minimal JSON reader with the same strictness as link_click.cpp (escapes
// decoded, unknown keys skipped, trailing garbage rejected) so a crafted
// message cannot smuggle a wrong offset past the edit layer.
#include "render/task_toggle.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace mn::render {
namespace {

// MDN: minimal JSON reader — same shape as link_click.cpp (kept separate:
// link_click.cpp is pure logic with its own unit tests; duplicating the
// ~200-line reader is cheaper than a shared json_utils dependency now).
struct Cursor {
    std::string_view text;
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
            return false;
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

// MDN: unlike link_click (int, version constant) the offset is a full
// 64-bit unsigned integer — documents can exceed 2 GB only in theory, but
// the editor position type is 64-bit in Scintilla (Sci_Position).
bool parseJsonUInt64(Cursor& c, std::uint64_t& out) {
    skipWs(c);
    const size_t start = c.pos;
    std::uint64_t value = 0;
    bool anyDigit = false;
    while (c.pos < c.text.size() && c.text[c.pos] >= '0' && c.text[c.pos] <= '9') {
        anyDigit = true;
        // MDN: overflow guard — the incoming digit must fit alongside value:
        // value*10 + digit <= UINT64_MAX. (A simpler (MAX-9)/10 pre-check
        // wrongly rejected the exact UINT64_MAX on its final digit.)
        const std::uint64_t digit = static_cast<std::uint64_t>(c.text[c.pos] - '0');
        if (value > (UINT64_MAX - digit) / 10) {
            return false; // overflow
        }
        value = value * 10 + digit;
        ++c.pos;
    }
    if (!anyDigit || c.pos == start) {
        return false;
    }
    out = value;
    return true;
}

bool parseJsonBool(Cursor& c, bool& out) {
    skipWs(c);
    if (c.text.size() - c.pos >= 4 && c.text.compare(c.pos, 4, "true") == 0) {
        c.pos += 4;
        out = true;
        return true;
    }
    if (c.text.size() - c.pos >= 5 && c.text.compare(c.pos, 5, "false") == 0) {
        c.pos += 5;
        out = false;
        return true;
    }
    return false;
}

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
    if (ch == 't' || ch == 'f') {
        bool ignored = false;
        return parseJsonBool(c, ignored);
    }
    const size_t start = c.pos;
    while (c.pos < c.text.size() && c.text[c.pos] != ',' && c.text[c.pos] != '}' &&
           c.text[c.pos] != ']' && !isJsonSpace(c.text[c.pos])) {
        ++c.pos;
    }
    return c.pos > start;
}

} // namespace

bool parseTaskToggleMessage(std::string_view json, std::uint64_t& outOffset,
                            bool& outChecked) {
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
    bool sawOffset = false;
    bool sawChecked = false;
    std::uint64_t offset = 0;
    bool checked = false;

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
            typeOk = (value == "taskToggle");
        } else if (key == "v") {
            // MDN: version rides as an unsigned integer (same as linkClick's
            // int; reuse the 64-bit reader and range-check).
            std::uint64_t value = 0;
            if (!parseJsonUInt64(c, value)) {
                return false;
            }
            sawVersion = true;
            versionOk = (value == 1);
        } else if (key == "offset") {
            if (!parseJsonUInt64(c, offset)) {
                return false;
            }
            sawOffset = true;
        } else if (key == "checked") {
            if (!parseJsonBool(c, checked)) {
                return false;
            }
            sawChecked = true;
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

    skipWs(c);
    if (c.pos != json.size()) {
        return false;
    }
    if (!sawType || !typeOk || !sawVersion || !versionOk || !sawOffset || !sawChecked) {
        return false;
    }
    outOffset = offset;
    outChecked = checked;
    return true;
}

bool isValidTaskMarkerRange(std::uint64_t offset, std::uint64_t documentLength) {
    // Written as subtraction on purpose: `offset + 2 >= length` overflows
    // for offset near UINT64_MAX (e.g. UINT64_MAX-1 wraps to 0 and passes),
    // letting a forged offset reach the edit layer (audit 2026-12-28).
    return offset <= documentLength && documentLength - offset >= 3;
}

bool isTaskMarkerTriple(char openBracket, char state, char closeBracket) {
    return openBracket == '[' && closeBracket == ']' &&
           (state == ' ' || state == 'x' || state == 'X');
}

} // namespace mn::render
