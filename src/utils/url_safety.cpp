#include "utils/url_safety.h"

#include <cstddef>
#include <string>

namespace mn::utils {
namespace {

bool isAsciiSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

char lowerAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string_view trimAscii(std::string_view s) {
    size_t begin = 0;
    size_t end = s.size();
    while (begin < end && isAsciiSpace(s[begin])) {
        ++begin;
    }
    while (end > begin && isAsciiSpace(s[end - 1])) {
        --end;
    }
    return s.substr(begin, end - begin);
}

std::string lowerAsciiCopy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (const char c : s) {
        out.push_back(lowerAscii(c));
    }
    return out;
}

bool startsWithLower(std::string_view lower, std::string_view prefix) {
    return lower.size() >= prefix.size() && lower.compare(0, prefix.size(), prefix) == 0;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Decodes %XX escapes to raw bytes; malformed escapes stay as-is.
std::string percentDecode(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            const int hi = hexDigit(s[i + 1]);
            const int lo = hexDigit(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

// Normalizes a URI for identity comparison: trimmed, ASCII-lowercased,
// backslashes -> slashes, query/fragment stripped, percent-escapes decoded.
// Decoding is what makes "/preview/index.html" equal to both the raw UTF-8
// and the percent-encoded spelling WebView2 may report in NavigationStarting.
std::string normalizeForCompare(std::string_view uri) {
    const std::string_view trimmed = trimAscii(uri);
    std::string out;
    out.reserve(trimmed.size());
    for (const char c : trimmed) {
        if (c == '\\') {
            out.push_back('/');
        } else {
            out.push_back(lowerAscii(c));
        }
    }
    const size_t cut = out.find_first_of("?#");
    if (cut != std::string::npos) {
        out.resize(cut);
    }
    return percentDecode(out);
}

} // namespace

bool isSafeExternalUrl(std::string_view url) {
    const std::string_view trimmed = trimAscii(url);
    if (trimmed.empty()) {
        return false;
    }
    for (const char c : trimmed) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (byte <= 0x20 || byte == 0x7f) {
            return false;
        }
        if (c == '\\' || c == '"' || c == '<' || c == '>') {
            return false;
        }
    }
    const std::string lower = lowerAsciiCopy(trimmed);
    std::string_view rest;
    if (startsWithLower(lower, "http://")) {
        rest = trimmed.substr(7);
    } else if (startsWithLower(lower, "https://")) {
        rest = trimmed.substr(8);
    } else {
        return false;
    }
    // The authority runs up to the first '/', '?' or '#'. It must be non-empty:
    // "https://", "https:///path" and "https://?q" all have an empty authority.
    const size_t authorityEnd = rest.find_first_of("/?#");
    const std::string_view authority = rest.substr(0, authorityEnd);
    return !authority.empty();
}

bool isInternalPreviewUri(std::string_view uri, std::string_view hostPageUri) {
    if (uri.empty() || hostPageUri.empty()) {
        return false;
    }
    return normalizeForCompare(uri) == normalizeForCompare(hostPageUri);
}

bool isInternalPreviewResource(std::string_view uri, std::string_view previewDirUri) {
    if (uri.empty() || previewDirUri.empty()) {
        return false;
    }
    const std::string normalizedUri = normalizeForCompare(uri);
    std::string normalizedDir = normalizeForCompare(previewDirUri);
    if (normalizedDir.empty() || normalizedDir.back() != '/') {
        normalizedDir.push_back('/');
    }
    if (normalizedUri.size() <= normalizedDir.size() ||
        normalizedUri.compare(0, normalizedDir.size(), normalizedDir) != 0) {
        return false;
    }
    // Reject empty, "." and ".." path segments: a resource must stay inside
    // the preview directory even if the browser normalized the path lazily.
    const std::string_view rest(normalizedUri.data() + normalizedDir.size(),
                                normalizedUri.size() - normalizedDir.size());
    size_t pos = 0;
    while (pos <= rest.size()) {
        const size_t slash = rest.find('/', pos);
        const std::string_view segment =
            rest.substr(pos, slash == std::string_view::npos
                                 ? std::string_view::npos
                                 : slash - pos);
        if (segment.empty() || segment == "." || segment == "..") {
            return false;
        }
        if (slash == std::string_view::npos) {
            break;
        }
        pos = slash + 1;
    }
    return true;
}

} // namespace mn::utils
