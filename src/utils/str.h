// MarkdownNative — string utilities (all UTF-8<->UTF-16
// conversions in the Win32 boundary layer go through this module only).
#pragma once

#include <string>
#include <string_view>

namespace mn::utils {

// UTF-8 -> UTF-16. Invalid sequences are replaced on a best-effort basis
// (the call falls back to a lenient conversion when MB_ERR_INVALID_CHARS fails).
std::wstring utf8ToWide(std::string_view utf8);

// UTF-16 -> UTF-8.
std::string wideToUtf8(std::wstring_view wide);

// True when `utf8` contains no invalid UTF-8 byte sequences (strict
// MB_ERR_INVALID_CHARS). Empty input is valid. The preview pipeline gates
// every document on this before rendering: a lenient conversion would turn
// each invalid byte into U+FFFD (3 UTF-8 bytes), desyncing every protocol
// offset (taskToggle edits the wrong marker, section bounds shift).
bool isValidUtf8(std::string_view utf8);

// Converts bytes in `codePage` (a Win32 code page identifier, e.g. 1251 or
// CP_ACP) to UTF-8 through UTF-16. Empty input yields an empty string and
// returns true. CP_UTF8 (65001) is an UNCHECKED pass-through: the bytes are
// copied to `out` as-is (the caller is responsible for UTF-8 validity checks
// where it needs them; paste_command.cpp validates on that path). Returns
// false when the conversion fails. Shared by the paste command and the
// content pipeline — note the pipeline currently REFUSES non-UTF-8 buffers
// rather than converting them (offset sync, AGENTS.md §12), so the preview
// never receives converted text.
bool codePageToUtf8(std::string_view bytes, unsigned int codePage, std::string& out);

// ASCII-only lowercasing (locale independent).
std::string toLowerAscii(std::string_view s);

// Case-insensitive (ASCII) suffix/prefix tests.
bool endsWithAscii(std::string_view s, std::string_view suffix);
bool startsWithAscii(std::string_view s, std::string_view prefix);

} // namespace mn::utils
