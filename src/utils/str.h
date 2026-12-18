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

// ASCII-only lowercasing (locale independent).
std::string toLowerAscii(std::string_view s);

// Case-insensitive (ASCII) suffix/prefix tests.
bool endsWithAscii(std::string_view s, std::string_view suffix);
bool startsWithAscii(std::string_view s, std::string_view prefix);

} // namespace mn::utils
