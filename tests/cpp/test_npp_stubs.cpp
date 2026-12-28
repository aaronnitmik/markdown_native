// MDN: minimal N++ / Scintilla stubs for mdn_tests — the command TUs
// (task_toggle_command.cpp) reference the npp:: entry points, but the
// tests only exercise the PURE helpers (taskToggleShouldApply,
// isValidTaskMarkerRange, isTaskMarkerTriple). The stubs keep the command
// TU linkable without Notepad++; the gated applyTaskToggle path itself is
// covered by the live manual checklist (docs/checklists/manual.md).
#include "npp/npp_plugin_api.h"

namespace mn::npp {

bool isMarkdownBuffer() {
    return false;
}

HWND activeScintilla() {
    return nullptr;
}

} // namespace mn::npp
