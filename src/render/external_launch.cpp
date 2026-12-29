#include "render/external_launch.h"

#include <windows.h>

#include <shellapi.h>

#include <string>
#include <string_view>

#include "utils/log.h"
#include "utils/str.h"
#include "utils/url_safety.h"

namespace mn::render {
namespace {

bool isAsciiSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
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

// Safe log rendering of an untrusted URL: no control characters (a URL must
// not be able to inject lines into the log file), bounded length.
std::string describeForLog(std::string_view url) {
    constexpr size_t kMaxLoggedUrlChars = 200;
    const size_t n = url.size() < kMaxLoggedUrlChars ? url.size() : kMaxLoggedUrlChars;
    std::string out;
    out.reserve(n + 4);
    for (size_t i = 0; i < n; ++i) {
        const unsigned char c = static_cast<unsigned char>(url[i]);
        out.push_back(c < 0x20 || c == 0x7f ? '?' : static_cast<char>(c));
    }
    if (url.size() > kMaxLoggedUrlChars) {
        out += "...";
    }
    return out;
}

} // namespace

bool openExternalUrl(const std::string& url, const char* context) {
    const std::string where = context != nullptr ? context : "external-link";
    const std::string_view trimmed = trimAscii(url);
    if (!utils::isSafeExternalUrl(trimmed)) {
        utils::Log::warn(where + ": rejected non-http(s) URL (ignored): " +
                         describeForLog(trimmed));
        return false;
    }
    // Launch EXACTLY the string that passed the allowlist (no re-expansion,
    // no surrounding whitespace).
    const std::string launchUrl(trimmed);
    const std::wstring wide = utils::utf8ToWide(launchUrl);
    const HINSTANCE result =
        ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        utils::Log::warn(where + ": ShellExecuteW failed (code=" +
                         std::to_string(static_cast<long long>(reinterpret_cast<INT_PTR>(result))) +
                         ") for URL: " + describeForLog(launchUrl));
        return false;
    }
    utils::Log::info(where + ": opened in system browser: " + describeForLog(launchUrl));
    return true;
}

} // namespace mn::render
