// MarkdownNative — external URL launch gate (backlog P1.10).
// The ONLY place the preview is allowed to hand a URL to the operating
// system: ShellExecuteW("open") for strictly validated http:// and https://
// URLs. Everything else (file:, shell:, ms-*, cmd, javascript:, UNC, ...) is
// ignored and logged via utils::Log::warn.
#pragma once

#include <string>

namespace mn::render {

// Validates url with mn::utils::isSafeExternalUrl() and opens it in the
// system browser via ShellExecuteW. `context` names the caller for the log
// line ("linkClick", "navigation", "new-window"). Returns true only when the
// URL passed the allowlist and ShellExecuteW succeeded.
bool openExternalUrl(const std::string& url, const char* context);

} // namespace mn::render
