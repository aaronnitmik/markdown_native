// MarkdownNative — heading-based fold levels (backlog P1.2).
// Pure logic over bytes/lines — no Notepad++/Scintilla dependency.
//
// The levels follow the Scintilla fold-level contract (Scintilla.h):
//   line level = SC_FOLDLEVELBASE + sectionDepth, plus SC_FOLDLEVELHEADERFLAG
//   on the heading line itself. SectionDepth equals the heading level:
//   an ATX/Setext heading of level N (1..6) starts a fold of number N-1:
//     heading line  -> SC_FOLDLEVELBASE + (N-1) | SC_FOLDLEVELHEADERFLAG
//     body lines    -> SC_FOLDLEVELBASE + N
//   Lines before the first heading stay at SC_FOLDLEVELBASE (no header flag).
//
// Scintilla does not need the closing line of a fold: GetLastChild() walks
// subordinate lines until the next line whose number is not greater than the
// header's number (a heading of the same or higher level, or EOF).  Since a
// heading line itself carries the smaller number (N-1), the previous fold
// closes there automatically.
#pragma once

#include <string_view>
#include <vector>

namespace mn::markdown {

// Mirrors of the vendored Scintilla constants; static_assert'ed against
// Scintilla.h in the integration layer (fold_controller.cpp).
constexpr int kFoldLevelBase = 0x400;
constexpr int kFoldLevelHeaderFlag = 0x2000;

// Computes the per-line fold level for `text` (UTF-8 markdown, \n or \r\n).
// Heading semantics are delegated to findHeadings() so folding and section
// splitting always agree (ATX 1..6 with a space/tab/EOL after the hashes,
// Setext '='/'---' underlines, fenced code blocks ignored).
// The result has exactly countLines(text) entries: an empty document yields
// one line at SC_FOLDLEVELBASE.
std::vector<int> computeFoldLevels(std::string_view text);

} // namespace mn::markdown
