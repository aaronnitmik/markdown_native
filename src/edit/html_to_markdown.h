// MarkdownNative — clipboard HTML (CF_HTML) to Markdown conversion.
// Pure logic over bytes/strings: no Win32/Scintilla dependency, so the whole
// converter and the CF_HTML header parser are unit-testable in mdn_core.
//
// The Win32 side (clipboard access, charset transcoding, Scintilla insertion)
// lives in edit/paste_command.cpp.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace mn::edit {

// Parsed CF_HTML header fields. Offsets are byte offsets from the beginning
// of the raw clipboard buffer (per the "HTML Format" specification).
struct CfHtmlHeader {
    bool valid = false;        // a "Version:" header line was found
    bool hasFragment = false;  // StartFragment/EndFragment were parsed
    bool hasHtml = false;      // StartHTML/EndHTML were parsed
    size_t startFragment = 0;
    size_t endFragment = 0;
    size_t startHtml = 0;
    size_t endHtml = 0;
    std::string charset;       // lowercased; empty when the header has no charset=
};

// Raw fragment located in the clipboard buffer. `bytes` is a view into the
// input buffer and is NOT transcoded; the caller decodes `charset` if needed.
struct CfHtmlFragment {
    std::string_view bytes;
    std::string charset;   // lowercased; from the header or a <meta> tag; empty if unknown
    bool fromFragment = false;  // located via StartFragment/EndFragment
};

// Parses the CF_HTML header lines (first 4 KiB). Tolerant to CRLF/LF and to
// zero-padded or unpadded offsets.
CfHtmlHeader parseCfHtmlHeader(std::string_view raw);

// Extracts the HTML fragment from a CF_HTML buffer:
//   StartFragment/EndFragment -> StartHTML/EndHTML -> <!--StartFragment--> markers
//   -> the whole buffer (e.g. when a producer put bare HTML in "HTML Format").
CfHtmlFragment extractCfHtmlFragment(std::string_view raw);

// Lowercased charset from a <meta charset="..."> or
// <meta http-equiv="Content-Type" content="...; charset=..."> tag, or empty.
std::string detectCharsetFromHtml(std::string_view html);

// Converts an HTML fragment (UTF-8) to Markdown (UTF-8). No leading/trailing
// newlines are emitted; blocks are separated by one blank line.
std::string htmlToMarkdown(std::string_view html);

// Rewrites \r\n, \r and \n to `eol` ("\n", "\r\n" or "\r"). Used to match the
// document's Scintilla EOL mode before insertion.
std::string withLineEndings(std::string_view text, std::string_view eol);

} // namespace mn::edit
