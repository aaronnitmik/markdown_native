// MarkdownNative — "Paste as Markdown" command (Win32/Scintilla side).
//
// Clipboard access, charset transcoding of the CF_HTML payload and the
// undo-atomic Scintilla insertion live here. The HTML->Markdown conversion
// itself is pure logic in edit/html_to_markdown.cpp.
#include "edit/paste_command.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "Scintilla.h"
#include "edit/html_to_markdown.h"
#include "npp/npp_plugin_api.h"
#include "utils/log.h"
#include "utils/str.h"

namespace mn::edit {
namespace {

UINT htmlClipboardFormat() {
    // RegisterClipboardFormatW returns the same id for the same name, so it is
    // safe to call on every access (no caching needed).
    return RegisterClipboardFormatW(L"HTML Format");
}

// Opens the clipboard with a few retries: another process may hold it briefly.
bool openClipboardWithRetry() {
    const HWND owner = npp::g_nppData._nppHandle;
    for (int attempt = 0; attempt < 10; ++attempt) {
        if (OpenClipboard(owner) != FALSE) {
            return true;
        }
        Sleep(10);
    }
    return false;
}

// Reads a clipboard format into a byte buffer. Returns false when the format
// is absent or empty. Caller must have the clipboard open.
bool readClipboardBytes(UINT format, std::string& out) {
    out.clear();
    HANDLE handle = GetClipboardData(format);
    if (handle == nullptr) {
        return false;
    }
    const SIZE_T size = GlobalSize(handle);
    if (size == 0) {
        return false;
    }
    const void* data = GlobalLock(handle);
    if (data == nullptr) {
        return false;
    }
    // Do not copy the terminating NULs: the buffer length is the payload.
    out.assign(static_cast<const char*>(data), size);
    GlobalUnlock(handle);
    // CF_HTML is a text format; trim at the first NUL if a producer included one.
    const size_t nul = out.find('\0');
    if (nul != std::string::npos) {
        out.resize(nul);
    }
    return !out.empty();
}

// Reads CF_UNICODETEXT (UTF-16LE) and converts it to UTF-8.
bool readClipboardUnicodeText(std::string& outUtf8) {
    outUtf8.clear();
    HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    if (handle == nullptr) {
        return false;
    }
    const SIZE_T bytes = GlobalSize(handle);
    if (bytes < sizeof(wchar_t)) {
        return false;
    }
    const auto* data = static_cast<const wchar_t*>(GlobalLock(handle));
    if (data == nullptr) {
        return false;
    }
    size_t length = bytes / sizeof(wchar_t);
    while (length > 0 && data[length - 1] == L'\0') {
        --length;
    }
    std::wstring wide(data, length);
    GlobalUnlock(handle);
    outUtf8 = utils::wideToUtf8(wide);
    return !outUtf8.empty();
}

// Maps a CF_HTML charset label to a Win32 code page; 0 when unknown.
UINT codePageFromCharset(std::string_view charset) {
    std::string cs(charset);
    for (char& c : cs) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    if (cs == "utf-8" || cs == "utf8" || cs == "unicode-1-1-utf-8") {
        return CP_UTF8;
    }
    if (cs == "windows-1250") return 1250;
    if (cs == "windows-1251") return 1251;
    if (cs == "windows-1252" || cs == "iso-8859-1" || cs == "latin1" || cs == "latin-1") {
        return 1252;
    }
    if (cs == "windows-1253") return 1253;
    if (cs == "windows-1254") return 1254;
    if (cs == "windows-1255") return 1255;
    if (cs == "windows-1256") return 1256;
    if (cs == "windows-1257") return 1257;
    if (cs == "windows-1258") return 1258;
    if (cs == "koi8-r") return 20866;
    if (cs == "koi8-u") return 21866;
    if (cs == "iso-8859-2") return 28592;
    if (cs == "iso-8859-5") return 28595;
    if (cs == "iso-8859-7") return 28597;
    if (cs == "iso-8859-9") return 28599;
    if (cs == "iso-8859-15") return 28605;
    if (cs == "shift_jis" || cs == "shift-jis" || cs == "sjis") return 932;
    if (cs == "gbk" || cs == "gb2312" || cs == "gb18030") return 936;
    if (cs == "big5") return 950;
    if (cs == "euc-kr") return 949;
    return 0;
}

// Converts bytes in `codePage` to UTF-8. Returns false on conversion failure.
bool codePageToUtf8(std::string_view bytes, UINT codePage, std::string& out) {
    if (bytes.empty()) {
        out.clear();
        return true;
    }
    const DWORD flags = (codePage == CP_UTF8) ? MB_ERR_INVALID_CHARS : 0;
    const int wideLen = MultiByteToWideChar(codePage, flags, bytes.data(),
                                            static_cast<int>(bytes.size()), nullptr, 0);
    if (wideLen <= 0) {
        return false;
    }
    std::wstring wide(static_cast<size_t>(wideLen), L'\0');
    if (MultiByteToWideChar(codePage, flags, bytes.data(), static_cast<int>(bytes.size()),
                            wide.data(), wideLen) <= 0) {
        return false;
    }
    out = utils::wideToUtf8(wide);
    return true;
}

// Validates that a UTF-8 payload has no invalid byte sequences.
bool isValidUtf8(std::string_view bytes) {
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(),
                               static_cast<int>(bytes.size()), nullptr, 0) > 0;
}

// Decodes `raw` using the header/meta charset; falls back to UTF-8, then ACP.
std::string decodeFragmentBytes(std::string_view bytes, std::string_view charset) {
    std::string out;
    const UINT cp = codePageFromCharset(charset);
    if (cp != 0) {
        if (codePageToUtf8(bytes, cp, out)) {
            return out;
        }
    }
    // Unspecified / unknown charset: UTF-8 is the modern CF_HTML default.
    if (isValidUtf8(bytes)) {
        return std::string(bytes);
    }
    // Last resort: the system ANSI code page (covers legacy ANSI producers).
    if (codePageToUtf8(bytes, CP_ACP, out)) {
        return out;
    }
    // Lossy UTF-8 conversion so the user still gets text, not nothing.
    return std::string(bytes);
}

std::string_view eolForMode(int mode) {
    switch (mode) {
    case SC_EOL_CRLF:
        return "\r\n";
    case SC_EOL_CR:
        return "\r";
    default:
        return "\n";
    }
}

// Scoped SCI_BEGINUNDOACTION / SCI_ENDUNDOACTION pair.
class UndoActionGuard {
public:
    explicit UndoActionGuard(bool active) : m_active(active) {
        if (m_active) {
            npp::sciSend(SCI_BEGINUNDOACTION);
        }
    }
    ~UndoActionGuard() {
        if (m_active) {
            npp::sciSend(SCI_ENDUNDOACTION);
        }
    }
    UndoActionGuard(const UndoActionGuard&) = delete;
    UndoActionGuard& operator=(const UndoActionGuard&) = delete;

private:
    bool m_active;
};

// Replaces `markdownUtf8` at the current selection in the active Scintilla.
bool insertAtSelectionImpl(std::string_view markdownUtf8, std::string_view eol) {
    if (markdownUtf8.empty()) {
        return false;
    }
    if (npp::activeScintilla() == nullptr) {
        return false;
    }
    if (npp::sciSend(SCI_GETREADONLY) != 0) {
        utils::Log::warn("paste as markdown: document is read-only");
        return false;
    }

    const std::string text = withLineEndings(markdownUtf8, eol);

    const LRESULT selStartRaw = npp::sciSend(SCI_GETSELECTIONSTART);
    const LRESULT selEndRaw = npp::sciSend(SCI_GETSELECTIONEND);
    const int64_t selStart = static_cast<int64_t>(selStartRaw);
    const int64_t selEnd = static_cast<int64_t>(selEndRaw);
    if (selStart < 0 || selEnd < 0) {
        return false;
    }

    UndoActionGuard undoGuard(true);
    // Replace the selection (or the empty range at the caret) in place.
    npp::sciSend(SCI_SETTARGETSTART, static_cast<WPARAM>(selStart));
    npp::sciSend(SCI_SETTARGETEND, static_cast<WPARAM>(selEnd));
    const LRESULT replaced =
        npp::sciSend(SCI_REPLACETARGET, static_cast<WPARAM>(text.size()),
                     reinterpret_cast<LPARAM>(text.data()));
    if (replaced < 0 || static_cast<size_t>(replaced) != text.size()) {
        utils::Log::error("paste as markdown: SCI_REPLACETARGET failed");
        return false;
    }
    const int64_t caret = selStart + static_cast<int64_t>(text.size());
    npp::sciSend(SCI_SETSEL, static_cast<WPARAM>(caret), static_cast<LPARAM>(caret));
    npp::sciSend(SCI_SCROLLCARET);
    return true;
}

} // namespace

// -- Scintilla insertion -----------------------------------------------------

bool insertMarkdownAtSelection(std::string_view markdownUtf8, std::string_view eol) {
    return insertAtSelectionImpl(markdownUtf8, eol);
}

// -- Clipboard ---------------------------------------------------------------

bool readClipboardHtmlRaw(std::string& out) {
    out.clear();
    if (!openClipboardWithRetry()) {
        utils::Log::warn("paste as markdown: OpenClipboard failed");
        return false;
    }
    const bool ok = readClipboardBytes(htmlClipboardFormat(), out);
    CloseClipboard();
    return ok;
}

std::string cfHtmlToUtf8(std::string_view raw) {
    const CfHtmlFragment fragment = extractCfHtmlFragment(raw);
    if (fragment.bytes.empty()) {
        return {};
    }
    return decodeFragmentBytes(fragment.bytes, fragment.charset);
}

bool readClipboardContent(ClipboardContent& out) {
    out = ClipboardContent{};
    if (!openClipboardWithRetry()) {
        utils::Log::warn("paste as markdown: OpenClipboard failed");
        return false;
    }
    std::string rawHtml;
    const bool hasHtml = readClipboardBytes(htmlClipboardFormat(), rawHtml);
    const bool hasText = readClipboardUnicodeText(out.textUtf8);
    CloseClipboard();

    out.hasText = hasText;
    if (hasHtml) {
        out.htmlUtf8 = cfHtmlToUtf8(rawHtml);
        out.hasHtml = !out.htmlUtf8.empty();
        // Keep the raw payload visible for diagnostics: if the HTML format is
        // present but produced no fragment, the plain-text fallback is used.
        if (!out.hasHtml) {
            utils::Log::warn("paste as markdown: HTML Format had no usable fragment");
        }
    }
    return out.hasHtml || out.hasText;
}

// -- Command -----------------------------------------------------------------

void cmdPasteAsMarkdown() {
    try {
        // Gate: only markdown buffers (same rule as the other editing
        // commands, AGENTS.md §11).
        if (!npp::isMarkdownBuffer()) {
            utils::Log::info("paste as markdown: skipped (not a markdown buffer)");
            return;
        }

        ClipboardContent content;
        if (!readClipboardContent(content)) {
            utils::Log::info("paste as markdown: clipboard has no HTML/text");
            return;
        }

        if (content.hasHtml) {
            std::string markdown = htmlToMarkdown(content.htmlUtf8);
            if (!markdown.empty()) {
                const int eolMode = static_cast<int>(npp::sciSend(SCI_GETEOLMODE));
                if (insertMarkdownAtSelection(markdown, eolForMode(eolMode))) {
                    utils::Log::info("paste as markdown: inserted " +
                                     std::to_string(markdown.size()) + " bytes from HTML");
                }
                return;
            }
            utils::Log::warn("paste as markdown: HTML produced empty markdown, trying text");
        }

        // Fallback: clipboard has no HTML format (or it converted to nothing):
        // paste the plain text exactly as copied, still in one undo action.
        if (content.hasText && !content.textUtf8.empty()) {
            const int eolMode = static_cast<int>(npp::sciSend(SCI_GETEOLMODE));
            if (insertMarkdownAtSelection(content.textUtf8, eolForMode(eolMode))) {
                utils::Log::info("paste as markdown: inserted plain text fallback (" +
                                 std::to_string(content.textUtf8.size()) + " bytes)");
            }
        }
    } catch (...) {
        utils::Log::error("cmdPasteAsMarkdown: exception swallowed");
    }
}

} // namespace mn::edit
