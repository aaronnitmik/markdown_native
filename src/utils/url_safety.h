// MarkdownNative — URL safety policy for the preview (backlog P1.10).
// Pure string logic, no Win32 dependency (unit-tested in
// tests/cpp/test_link_safety.cpp).
#pragma once

#include <string_view>

namespace mn::utils {

// Strict allowlist for URLs opened in the system browser (ShellExecuteW).
// Accepted: absolute http:// or https:// URLs with a non-empty authority.
//  - the scheme is compared ASCII case-insensitively;
//  - leading/trailing ASCII whitespace (space, tab, CR, LF) is trimmed;
//  - whitespace/control characters inside the URL (U+0000..U+0020, U+007F),
//    a backslash, or the markup delimiters '"', '<', '>' reject it
//    (browsers normalize '\' to '/' — "https://evil.example\@good.example" —
//    and ShellExecuteW must not see quotes or angle brackets in a URL).
// Rejected: file:, shell:, ms-*, cmd, javascript:, vbscript:, data:, ftp:,
// mailto:, UNC / protocol-relative "//host", single-slash "https:/host",
// relative paths, empty strings and URLs with an empty authority
// ("https://", "https:///path", "https://?q").
bool isSafeExternalUrl(std::string_view url);

// True only when uri identifies the internal preview host page: exact match
// on scheme + path with hostPageUri after normalization — ASCII
// case-insensitive, query/fragment ignored, percent-escapes decoded and
// backslashes treated as slashes. An empty uri is never internal.
bool isInternalPreviewUri(std::string_view uri, std::string_view hostPageUri);

// True only when uri is a file:// resource inside the preview directory (the
// host page, the bundle, local images). Same normalization as above; "..",
// "." and empty path segments after the directory prefix are rejected, so
// "file:///C:/.../preview/../secret.txt" is NOT internal. previewDirUri may
// be given with or without a trailing slash.
bool isInternalPreviewResource(std::string_view uri, std::string_view previewDirUri);

} // namespace mn::utils
