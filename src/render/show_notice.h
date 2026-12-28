// MarkdownNative — standalone host→preview notice messages (protocol type
// showNotice). Pure logic: JSON escaping + message builders. No Win32,
// WebView2 or Notepad++ dependencies (unit-tested in tests/cpp/test_show_notice.cpp).
//
// Protocol (AGENTS.md §12; schema source of truth: preview/src/api.js):
//   C++ → JS: {"type":"showNotice","v":1,"text":"...","kind":"encoding"}
// A notice is NOT a document render: the preview clears the rendered sections
// and shows `text` in a single .mdn-notice element. It replaces the old fake
// setContent with sections:[] — that payload rendered nothing and its message
// was silently lost (review-ergo-5 blocker 2).
#pragma once

#include <string>

namespace mn::render {

// Escapes a UTF-8 string for embedding in a JSON string literal: quotes,
// backslashes and control characters (< 0x20) are escaped; non-ASCII UTF-8
// bytes pass through unchanged — valid JSON, and the transport converts the
// whole payload UTF-8 → UTF-16 before PostWebMessageAsJson. In particular a
// newline becomes the two characters `\` + `n`, never a raw 0x0A byte.
std::string jsonEscape(const std::string& s);

// Builds {"type":"showNotice","v":1,"text":<text>,"kind":<kind>}.
std::string buildShowNoticeJson(const std::string& text, const std::string& kind);

// The user-facing non-UTF-8 notice text (kept in one place so the C++ log/tests
// and the message builders share it).
const std::string& encodingNoticeText();

// Builds the encoding notice message: kind "encoding", text encodingNoticeText().
std::string buildEncodingNoticeJson();

} // namespace mn::render
