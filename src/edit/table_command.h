// MarkdownNative — "Format Table" command (Win32/Scintilla side).
//
// Thin adapter around the pure GFM table logic in edit/table_format.h:
// reads the document (or just the relevant range) from the active Scintilla,
// locates the table at the caret/selection start, and replaces the block in
// one undo action (SCI_TARGET* inside SCI_BEGINUNDOACTION/SCI_ENDUNDOACTION).
#pragma once

namespace mn::edit {

// Menu command "Format Table" (backlog P1.8). No-op (with a log line) when
// the buffer is not Markdown or the caret/selection start is not inside a
// valid GFM table.
void cmdFormatTable();

} // namespace mn::edit
