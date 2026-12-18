// MarkdownNative — editor highlighting controller (M5, ADR-0002).
// Owns the container styling of the active markdown buffer: switches the
// Scintilla view to the null lexer, applies the markdown_styler runs and the
// theme palette, and restores the buffer's own lexer when leaving.
#pragma once

#include <string>

namespace mn::highlight {

// True while the current buffer is container-styled by us (markdown + on).
bool isHighlightActive();

// Enables/disables highlighting for the current buffer (checked against
// npp::isMarkdownBuffer). Restyle + lexer switch happen synchronously.
void setHighlightEnabled(bool enabled);

// Full restyle of the current buffer (text changed / buffer activated /
// theme switched). No-op when highlighting is off or the buffer is not
// markdown.
void restyleDocument();

// Re-applies the theme palette (NPPN_DARKMODECHANGED / NPPN_WORDSTYLESUPDATED)
// and restyles.
void refreshPalette();

} // namespace mn::highlight
