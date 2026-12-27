// MarkdownNative — heading-based code folding integration (backlog P1.2).
//
// The fold levels themselves are pure logic in markdown/heading_folding.h;
// this controller is the Scintilla side: it applies the levels to a control,
// shows the host's fold margin (margin 3) and enables Scintilla's built-in
// click-to-fold (SC_AUTOMATICFOLD_CLICK), so no SCN_MARGINCLICK handler is
// needed. Passing enabled = false resets the document's levels, expands every
// fold and restores the host's margin/autofold state.
#pragma once

#include <windows.h>

#include <string_view>

namespace mn::highlight {

// Applies heading fold levels for `text` to `sci` and enables the fold margin.
// When `enabled` is false the fold levels are cleared and the margin/autofold
// state is restored (folding disabled in settings).
void applyHeadingFolding(HWND sci, std::string_view text, bool enabled);

// Restores the host's margin/autofold state for `sci` and drops our fold
// levels. The levels are cleared only when the control still shows the
// document they were computed for: after a buffer switch the document pointer
// belongs to the new buffer and N++ has already configured the margin for its
// language, so the new document's own (e.g. C++) folding is left untouched.
void releaseHeadingFolding(HWND sci);

} // namespace mn::highlight
