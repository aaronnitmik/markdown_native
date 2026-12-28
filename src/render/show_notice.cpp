#include "render/show_notice.h"

#include <cstdio>

namespace mn::render {

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (const char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char tmp[8]{};
                snprintf(tmp, sizeof(tmp), "\\u%04x",
                         static_cast<unsigned int>(static_cast<unsigned char>(c)));
                out += tmp;
            } else {
                out += c;
            }
        }
    }
    return out;
}

std::string buildShowNoticeJson(const std::string& text, const std::string& kind) {
    // MDN: Fix 5 (review-ergo-5 blocker 1) — the old encoding notice was a
    // hand-written setContent literal; the text now goes through jsonEscape,
    // so newlines/quotes/control characters can never produce invalid JSON
    // (PostWebMessageAsJson would return E_INVALIDARG and deliver nothing).
    // No "sections" field: a notice is not a document (see show_notice.h).
    std::string json = "{\"type\":\"showNotice\",\"v\":1,\"text\":\"";
    json += jsonEscape(text);
    json += "\",\"kind\":\"";
    json += jsonEscape(kind);
    json += "\"}";
    return json;
}

const std::string& encodingNoticeText() {
    // MDN: review-ergo-5 — meaning preserved from the old notice; the arrow is
    // a literal UTF-8 "→" (U+2192) and stays valid JSON through the
    // passthrough in jsonEscape.
    static const std::string kText =
        "This document is not UTF-8 encoded.\n\n"
        "The preview requires UTF-8 to map edits back to the source.\n\n"
        "Convert: Encoding → Convert to UTF-8, then save.";
    return kText;
}

std::string buildEncodingNoticeJson() {
    return buildShowNoticeJson(encodingNoticeText(), "encoding");
}

} // namespace mn::render
