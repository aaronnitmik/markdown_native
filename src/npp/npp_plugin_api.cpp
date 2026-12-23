#include "npp/npp_plugin_api.h"

#include "Notepad_plus_msgs.h"
#include "utils/log.h"
#include "utils/str.h"

namespace mn::npp {

NppData g_nppData{};

bool isMarkdownBuffer() {
    wchar_t ext[MAX_PATH]{};
    const auto ok = nppSend(NPPM_GETEXTPART, MAX_PATH, reinterpret_cast<LPARAM>(ext));
    if (ok) {
        const std::string utf8 = utils::wideToUtf8(ext);
        for (const std::string_view candidate : {".md", ".markdown", ".mdown", ".mkd"}) {
            if (utils::endsWithAscii(utf8, candidate)) {
                return true;
            }
        }
    }
    // MDN: a buffer is also Markdown when the host language
    // itself is Markdown (e.g. an untitled buffer the user switched to
    // "Markdown"): extensions alone are not enough. The vendored LangType
    // enum has no L_MARKDOWN constant, so compare the localized language name
    // obtained through NPPM_GETLANGUAGENAME.
    int langType = 0;
    if (nppSend(NPPM_GETCURRENTLANGTYPE, 0, reinterpret_cast<LPARAM>(&langType))) {
        const int len = static_cast<int>(
            nppSend(NPPM_GETLANGUAGENAME, static_cast<WPARAM>(langType), 0));
        if (len > 0) {
            std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
            nppSend(NPPM_GETLANGUAGENAME, static_cast<WPARAM>(langType),
                    reinterpret_cast<LPARAM>(buf.data()));
            buf.resize(wcslen(buf.c_str()));
            const std::string name = utils::toLowerAscii(utils::wideToUtf8(buf));
            if (utils::startsWithAscii(name, "markdown")) {
                return true;
            }
        }
    }
    return false;
}

std::wstring currentFilePath() {
    wchar_t path[MAX_PATH]{};
    const auto ok = nppSend(NPPM_GETFULLCURRENTPATH, MAX_PATH, reinterpret_cast<LPARAM>(path));
    if (!ok) {
        return {};
    }
    return std::wstring(path);
}

HWND activeScintilla() {
    int which = 0;
    nppSend(NPPM_GETCURRENTSCINTILLA, 0, reinterpret_cast<LPARAM>(&which));
    return which == 0 ? g_nppData._scintillaMainHandle : g_nppData._scintillaSecondHandle;
}

std::wstring pluginConfigDir() {
    const auto len = static_cast<int>(nppSend(NPPM_GETPLUGINSCONFIGDIR, 0, 0));
    if (len <= 0) {
        return {};
    }
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    nppSend(NPPM_GETPLUGINSCONFIGDIR, static_cast<WPARAM>(buf.size()),
            reinterpret_cast<LPARAM>(buf.data()));
    buf.resize(wcslen(buf.c_str()));
    return buf;
}

} // namespace mn::npp
