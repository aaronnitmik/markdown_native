// MarkdownNative — task-list checkbox click (M4, AGENTS.md §5.6).
#pragma once

#include <cstdint>

namespace mn::render {

// Applies a taskToggle{offset, checked} message from the preview: flips the
// "[ ]"/"[x]" marker at the given UTF-8 byte offset in the active document.
// Safe: markdown-buffer gate, read-only gate, full three-byte marker
// validation (see task_toggle.h), overflow-proof bounds check, one undo
// action. Must run on the N++ UI thread.
void applyTaskToggle(std::uint64_t offset, bool checked);

// Pure decision table for the marker edit: true when the three bytes form a
// valid "[ ]"/"[x]"/"[X]" marker AND the requested state differs from the
// current one (no-op otherwise). Exposed for unit tests (no Scintilla).
bool taskToggleShouldApply(char openBracket, char state, char closeBracket, bool checked);

} // namespace mn::render
