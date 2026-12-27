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

} // namespace mn::render
