// MarkdownNative — taskToggle protocol message parsing (backlog P1.10,
// roadmap M4). Pure logic, no Win32 dependency (unit-tested in
// tests/cpp/test_task_toggle.cpp).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace mn::render {

// Parses a JS -> C++ taskToggle message:
// {"type":"taskToggle","v":1,"offset":123,"checked":true}
// Returns true and fills outOffset/outChecked only for a well-formed JSON
// object of that type with protocol version 1, a non-negative integer offset
// and a boolean checked. Unknown keys are skipped; trailing non-whitespace
// after the closing brace is rejected. Same reader rules as link_click.cpp.
bool parseTaskToggleMessage(std::string_view json, std::uint64_t& outOffset,
                            bool& outChecked);

// Pure validation of a task-toggle marker range (audit 2026-12-28):
// - bounds: offset within the document with room for the full three-byte
//   marker, written WITHOUT arithmetic on offset (`offset + 2` overflows
//   near UINT64_MAX and would pass the old check);
// - marker grammar: all three bytes must be '[', one of ' '/'x'/'X', ']'.
// Returns true when the marker at offset may be edited; a marker already
// in the target state still returns true (the caller decides whether the
// flip is a no-op).
bool isValidTaskMarkerRange(std::uint64_t offset, std::uint64_t documentLength);

// Validates the three marker bytes '[', state, ']' (state is ' ', 'x' or
// 'X'). Pure logic twin of the SCI_GETCHARAT reads in
// task_toggle_command.cpp so the negative cases live in unit tests.
bool isTaskMarkerTriple(char openBracket, char state, char closeBracket);

} // namespace mn::render
