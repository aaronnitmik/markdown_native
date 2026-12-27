// MarkdownNative — task-list checkbox click (M4, AGENTS.md §5.6).
#pragma once

#include <cstdint>

namespace mn::render {

// Applies a taskToggle{offset, checked} message from the preview: flips the
// "[ ]"/"[x]" marker at the given UTF-8 byte offset in the active document.
// Safe: markdown-buffer gate, read-only gate, marker-byte validation, one
// undo action. Must run on the N++ UI thread.
void applyTaskToggle(std::uint64_t offset, bool checked);

} // namespace mn::render
