// MarkdownNative — linkClick protocol message parsing (backlog P1.10).
// Pure logic, no Win32 dependency (unit-tested in tests/cpp/test_link_safety.cpp).
#pragma once

#include <string>
#include <string_view>

namespace mn::render {

// Parses a JS -> C++ linkClick message:
// {"type":"linkClick","v":1,"url":"..."}
// Returns true and fills outUrl only for a well-formed JSON object of that
// type with protocol version 1 and a string url. JSON escapes (including
// \uXXXX and surrogate pairs) are decoded to UTF-8; unknown keys are skipped;
// trailing non-whitespace after the closing brace is rejected.
// NOTE: this validates the message shape only — the URL policy is
// mn::utils::isSafeExternalUrl(), applied by the caller before ShellExecuteW.
bool parseLinkClickMessage(std::string_view json, std::string& outUrl);

} // namespace mn::render
