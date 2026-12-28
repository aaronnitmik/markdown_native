// Unit tests for the host→preview showNotice message (Fix 5, review-ergo-5
// blockers 1+2): JSON escaping, wire-shape validity and the encoding notice
// payload. Pure logic — no Notepad++/WebView2 (see render/show_notice.h).
#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "render/show_notice.h"

namespace mn::render {
namespace {

// ---------------------------------------------------------------------------
// Minimal strict JSON reader (RFC 8259 subset: objects, arrays, strings,
// numbers, true/false/null). Independent of the production escaper, so the
// test really proves the emitted payload parses as JSON — the old
// hand-written notice is exactly what a self-referential check would miss.
// ---------------------------------------------------------------------------
struct JsonValue {
    enum class Kind { Null, Bool, Number, String, Array, Object };
    Kind kind = Kind::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<JsonValue> array;
    std::map<std::string, JsonValue> object;
};

class JsonReader {
public:
    explicit JsonReader(std::string_view text) : m_text(text) {}

    bool parse(JsonValue& out) {
        skipWs();
        if (!parseValue(out, 0)) return false;
        skipWs();
        return m_pos == m_text.size();
    }

private:
    std::string_view m_text;
    size_t m_pos = 0;

    static bool isSpace(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    }

    void skipWs() {
        while (m_pos < m_text.size() && isSpace(m_text[m_pos])) ++m_pos;
    }

    bool parseValue(JsonValue& out, int depth) {
        if (depth > 32) return false;
        skipWs();
        if (m_pos >= m_text.size()) return false;
        const char c = m_text[m_pos];
        if (c == '{') return parseObject(out, depth);
        if (c == '[') return parseArray(out, depth);
        if (c == '"') {
            out.kind = JsonValue::Kind::String;
            return parseString(out.str);
        }
        if (c == 't') return parseLiteral("true", out, JsonValue::Kind::Bool, true);
        if (c == 'f') return parseLiteral("false", out, JsonValue::Kind::Bool, false);
        if (c == 'n') return parseLiteral("null", out, JsonValue::Kind::Null, false);
        return parseNumber(out);
    }

    bool parseLiteral(std::string_view lit, JsonValue& out, JsonValue::Kind kind, bool value) {
        if (m_text.substr(m_pos, lit.size()) != lit) return false;
        m_pos += lit.size();
        out.kind = kind;
        out.boolean = value;
        return true;
    }

    bool parseNumber(JsonValue& out) {
        const size_t start = m_pos;
        if (m_pos < m_text.size() && m_text[m_pos] == '-') ++m_pos;
        const size_t digitsStart = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') ++m_pos;
        if (m_pos == digitsStart) return false;
        if (m_pos < m_text.size() && m_text[m_pos] == '.') {
            ++m_pos;
            const size_t fracStart = m_pos;
            while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') ++m_pos;
            if (m_pos == fracStart) return false;
        }
        if (m_pos < m_text.size() && (m_text[m_pos] == 'e' || m_text[m_pos] == 'E')) {
            ++m_pos;
            if (m_pos < m_text.size() && (m_text[m_pos] == '+' || m_text[m_pos] == '-')) ++m_pos;
            const size_t expStart = m_pos;
            while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') ++m_pos;
            if (m_pos == expStart) return false;
        }
        out.kind = JsonValue::Kind::Number;
        out.number = std::stod(std::string(m_text.substr(start, m_pos - start)));
        return true;
    }

    bool parseHex4(uint32_t& value) {
        if (m_pos + 4 > m_text.size()) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = m_text[m_pos + static_cast<size_t>(i)];
            int digit = -1;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            if (digit < 0) return false;
            value = (value << 4) | static_cast<uint32_t>(digit);
        }
        m_pos += 4;
        return true;
    }

    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parseString(std::string& out) {
        if (m_pos >= m_text.size() || m_text[m_pos] != '"') return false;
        ++m_pos;
        std::string result;
        while (m_pos < m_text.size()) {
            const unsigned char c = static_cast<unsigned char>(m_text[m_pos++]);
            if (c == '"') {
                out = std::move(result);
                return true;
            }
            if (c < 0x20) return false; // raw control character in a string
            if (c != '\\') {
                result.push_back(static_cast<char>(c));
                continue;
            }
            if (m_pos >= m_text.size()) return false;
            const char esc = m_text[m_pos++];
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
                uint32_t cp = 0;
                if (!parseHex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (m_pos + 1 < m_text.size() && m_text[m_pos] == '\\' &&
                        m_text[m_pos + 1] == 'u') {
                        m_pos += 2;
                        uint32_t low = 0;
                        if (!parseHex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else {
                        return false;
                    }
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return false;
                }
                appendUtf8(result, cp);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }

    bool parseObject(JsonValue& out, int depth) {
        out.kind = JsonValue::Kind::Object;
        ++m_pos; // '{'
        skipWs();
        if (m_pos < m_text.size() && m_text[m_pos] == '}') {
            ++m_pos;
            return true;
        }
        for (;;) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (m_pos >= m_text.size() || m_text[m_pos] != ':') return false;
            ++m_pos;
            JsonValue value;
            if (!parseValue(value, depth + 1)) return false;
            out.object[key] = std::move(value);
            skipWs();
            if (m_pos < m_text.size() && m_text[m_pos] == ',') {
                ++m_pos;
                continue;
            }
            if (m_pos < m_text.size() && m_text[m_pos] == '}') {
                ++m_pos;
                return true;
            }
            return false;
        }
    }

    bool parseArray(JsonValue& out, int depth) {
        out.kind = JsonValue::Kind::Array;
        ++m_pos; // '['
        skipWs();
        if (m_pos < m_text.size() && m_text[m_pos] == ']') {
            ++m_pos;
            return true;
        }
        for (;;) {
            JsonValue value;
            if (!parseValue(value, depth + 1)) return false;
            out.array.push_back(std::move(value));
            skipWs();
            if (m_pos < m_text.size() && m_text[m_pos] == ',') {
                ++m_pos;
                continue;
            }
            if (m_pos < m_text.size() && m_text[m_pos] == ']') {
                ++m_pos;
                return true;
            }
            return false;
        }
    }
};

JsonValue mustParse(const std::string& json) {
    JsonValue value;
    JsonReader reader(json);
    EXPECT_TRUE(reader.parse(value)) << "invalid JSON: " << json;
    return value;
}

const std::string kArrow = "\xE2\x86\x92"; // U+2192 "→" in UTF-8

} // namespace

// ---------------------------------------------------------------------------
// jsonEscape
// ---------------------------------------------------------------------------
TEST(ShowNotice, JsonEscapeQuotesBackslashesAndControls) {
    EXPECT_EQ(jsonEscape("a\"b\\c"), "a\\\"b\\\\c");
    EXPECT_EQ(jsonEscape("line1\nline2\r\nline3\tend"), "line1\\nline2\\r\\nline3\\tend");
    EXPECT_EQ(jsonEscape(std::string("a\bb\fc", 5)), "a\\bb\\fc");
    // Other control characters become \u00XX (lowercase hex).
    EXPECT_EQ(jsonEscape(std::string("\x01\x1f", 2)), "\\u0001\\u001f");
}

TEST(ShowNotice, JsonEscapeLeavesUtf8TextAlone) {
    // Non-ASCII UTF-8 passes through unchanged: it is valid JSON and the
    // transport converts the whole payload to UTF-16.
    const std::string arrow = "Encoding " + kArrow + " Convert to UTF-8";
    EXPECT_EQ(jsonEscape(arrow), arrow);
    EXPECT_EQ(jsonEscape("Привет"), "Привет");
}

// ---------------------------------------------------------------------------
// buildShowNoticeJson
// ---------------------------------------------------------------------------
TEST(ShowNotice, BuildsDedicatedMessageShape) {
    const std::string json = buildShowNoticeJson("Hello", "encoding");
    EXPECT_EQ(json,
              "{\"type\":\"showNotice\",\"v\":1,\"text\":\"Hello\",\"kind\":\"encoding\"}");
    const JsonValue v = mustParse(json);
    ASSERT_EQ(v.kind, JsonValue::Kind::Object);
    EXPECT_EQ(v.object.at("type").str, "showNotice");
    EXPECT_EQ(v.object.at("v").kind, JsonValue::Kind::Number);
    EXPECT_EQ(v.object.at("v").number, 1.0);
    EXPECT_EQ(v.object.at("text").str, "Hello");
    EXPECT_EQ(v.object.at("kind").str, "encoding");
    // A notice is not a document render — there must be no sections field and
    // no setContent type (review-ergo-5 blocker 2).
    EXPECT_EQ(v.object.count("sections"), 0u);
    EXPECT_EQ(json.find("setContent"), std::string::npos);
    EXPECT_EQ(json.find("\"sections\""), std::string::npos);
}

TEST(ShowNotice, NewlinesAreEscapedNotRawControlBytes) {
    const std::string json = buildShowNoticeJson("line1\n\nline3\r\nend", "encoding");
    // No raw control byte anywhere in the payload (PostWebMessageAsJson would
    // reject the JSON with E_INVALIDARG — review-ergo-5 blocker 1).
    for (const char c : json) {
        const unsigned char uc = static_cast<unsigned char>(c);
        EXPECT_FALSE(uc < 0x20) << "raw control byte " << static_cast<int>(uc) << " in: " << json;
        EXPECT_NE(uc, 0x7F);
    }
    EXPECT_NE(json.find("\\n\\n"), std::string::npos);
    EXPECT_NE(json.find("\\r\\n"), std::string::npos);
    const JsonValue v = mustParse(json);
    EXPECT_EQ(v.object.at("text").str, "line1\n\nline3\r\nend");
}

TEST(ShowNotice, ArrowSurvivesAsLiteralUtf8AndDecodes) {
    const std::string json = buildShowNoticeJson("Convert: Encoding " + kArrow + " Convert", "encoding");
    // The arrow is the 3-byte UTF-8 sequence, not a "\u2192" text escape.
    EXPECT_NE(json.find(kArrow), std::string::npos);
    EXPECT_EQ(json.find("\\u2192"), std::string::npos);
    const JsonValue v = mustParse(json);
    EXPECT_EQ(v.object.at("text").str, "Convert: Encoding " + kArrow + " Convert");
}

TEST(ShowNotice, KindIsEscapedToo) {
    const std::string json = buildShowNoticeJson("t", "weird\"kind\\x");
    const JsonValue v = mustParse(json);
    EXPECT_EQ(v.object.at("kind").str, "weird\"kind\\x");
}

// ---------------------------------------------------------------------------
// buildEncodingNoticeJson — the exact payload content_pipeline sends.
// ---------------------------------------------------------------------------
TEST(ShowNotice, EncodingNoticeIsValidJson) {
    const std::string json = buildEncodingNoticeJson();
    const JsonValue v = mustParse(json);
    ASSERT_EQ(v.kind, JsonValue::Kind::Object);
    EXPECT_EQ(v.object.at("type").str, "showNotice");
    EXPECT_EQ(v.object.at("v").number, 1.0);
    EXPECT_EQ(v.object.at("kind").str, "encoding");
    EXPECT_EQ(json.find("\"sections\""), std::string::npos);
}

TEST(ShowNotice, EncodingNoticeTextAndEscaping) {
    const std::string json = buildEncodingNoticeJson();
    const JsonValue v = mustParse(json);
    const std::string& text = v.object.at("text").str;
    EXPECT_EQ(text, encodingNoticeText());
    // Meaning preserved from the old notice (review-ergo-5): not UTF-8, the
    // preview needs UTF-8 for offset mapping, convert to UTF-8 then save.
    EXPECT_NE(text.find("This document is not UTF-8 encoded."), std::string::npos);
    EXPECT_NE(text.find("The preview requires UTF-8 to map edits back to the source."),
              std::string::npos);
    EXPECT_NE(text.find("Convert: Encoding " + kArrow + " Convert to UTF-8, then save."),
              std::string::npos);
    // Newlines are data after decoding, but escaped on the wire.
    EXPECT_NE(text.find('\n'), std::string::npos);
    EXPECT_NE(json.find("\\n\\n"), std::string::npos);
    for (const char c : json) {
        EXPECT_FALSE(static_cast<unsigned char>(c) < 0x20) << "raw control byte in encoding notice";
    }
    EXPECT_EQ(text.find("sections"), std::string::npos);
}

TEST(ShowNotice, EncodingNoticeHasNoSectionsAndNoLegacyType) {
    const std::string json = buildEncodingNoticeJson();
    EXPECT_EQ(json.find("\"sections\""), std::string::npos);
    EXPECT_EQ(json.find("setContent"), std::string::npos);
    EXPECT_EQ(json.find("\"filePath\""), std::string::npos);
    const JsonValue v = mustParse(json);
    EXPECT_EQ(v.object.size(), 4u); // type, v, text, kind
}

} // namespace mn::render
