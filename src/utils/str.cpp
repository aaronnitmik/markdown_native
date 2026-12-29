#include "utils/str.h"

#include <windows.h>

namespace mn::utils {

std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const auto* src = reinterpret_cast<const char*>(utf8.data());
    const int srcLen = static_cast<int>(utf8.size());

    // Strict first: reject invalid sequences...
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, srcLen, nullptr, 0);
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (len <= 0) {
        // ...then retry leniently so callers get replacement chars, not an empty string.
        flags = 0;
        len = MultiByteToWideChar(CP_UTF8, flags, src, srcLen, nullptr, 0);
        if (len <= 0) {
            return {};
        }
    }

    std::wstring out(static_cast<size_t>(len), L'\0');
    const int written = MultiByteToWideChar(CP_UTF8, flags, src, srcLen, out.data(), len);
    if (written <= 0) {
        return {};
    }
    out.resize(static_cast<size_t>(written));
    return out;
}

bool codePageToUtf8(std::string_view bytes, unsigned int codePage, std::string& out) {
    if (bytes.empty()) {
        out.clear();
        return true;
    }
    if (codePage == CP_UTF8) {
        out = std::string(bytes);
        return true;
    }
    const auto* src = reinterpret_cast<const char*>(bytes.data());
    const int srcLen = static_cast<int>(bytes.size());
    const int wideLen =
        MultiByteToWideChar(static_cast<UINT>(codePage), 0, src, srcLen, nullptr, 0);
    if (wideLen <= 0) {
        return false;
    }
    std::wstring wide(static_cast<size_t>(wideLen), L'\0');
    if (MultiByteToWideChar(static_cast<UINT>(codePage), 0, src, srcLen, wide.data(),
                            wideLen) <= 0) {
        return false;
    }
    out = wideToUtf8(wide);
    return true;
}

bool isValidUtf8(std::string_view utf8) {
    if (utf8.empty()) {
        return true;
    }
    const auto* src = reinterpret_cast<const char*>(utf8.data());
    const int srcLen = static_cast<int>(utf8.size());
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, srcLen,
                               nullptr, 0) > 0;
}

std::string wideToUtf8(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    const auto* src = reinterpret_cast<const wchar_t*>(wide.data());
    const int srcLen = static_cast<int>(wide.size());

    int len = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, src, srcLen,
                                  nullptr, 0, nullptr, nullptr);
    DWORD flags = WC_ERR_INVALID_CHARS;
    if (len <= 0) {
        flags = 0;
        len = WideCharToMultiByte(CP_UTF8, flags, src, srcLen, nullptr, 0, nullptr, nullptr);
        if (len <= 0) {
            return {};
        }
    }

    std::string out(static_cast<size_t>(len), '\0');
    const int written =
        WideCharToMultiByte(CP_UTF8, flags, src, srcLen, out.data(), len, nullptr, nullptr);
    if (written <= 0) {
        return {};
    }
    out.resize(static_cast<size_t>(written));
    return out;
}

std::string toLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

bool endsWithAscii(std::string_view s, std::string_view suffix) {
    if (suffix.size() > s.size()) {
        return false;
    }
    const auto tail = s.substr(s.size() - suffix.size());
    return toLowerAscii(tail) == toLowerAscii(suffix);
}

bool startsWithAscii(std::string_view s, std::string_view prefix) {
    if (prefix.size() > s.size()) {
        return false;
    }
    const auto head = s.substr(0, prefix.size());
    return toLowerAscii(head) == toLowerAscii(prefix);
}

} // namespace mn::utils
