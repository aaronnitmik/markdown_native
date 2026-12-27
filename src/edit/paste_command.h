// MarkdownNative — "Paste as Markdown" command (Win32/Scintilla side).
//
// Reads the clipboard, runs the pure HTML->Markdown converter from
// edit/html_to_markdown.h and replaces the current selection (or inserts at
// the caret) in one Scintilla undo action. The native Notepad++ paste stays
// untouched: this is a separate menu command.
#pragma once

#include <string>
#include <string_view>

namespace mn::edit {

// Clipboard payload read from the Win32 clipboard, already transcoded to
// UTF-8. Split out so the command logic can be exercised without a window
// handle or Scintilla (and so the clipboard access stays in one place).
struct ClipboardContent {
    std::string htmlUtf8;   // decoded HTML fragment (empty when no HTML format)
    std::string textUtf8;   // CF_UNICODETEXT fallback (empty when absent)
    bool hasHtml = false;
    bool hasText = false;
};

// -- Clipboard (Win32, paste_command.cpp) ------------------------------------

// Reads "HTML Format" (CF_HTML) and/or CF_UNICODETEXT from the clipboard.
// Returns false when the clipboard is unavailable or holds neither format.
bool readClipboardContent(ClipboardContent& out);

// Raw "HTML Format" payload as bytes, for diagnostics/tests of the decoder.
bool readClipboardHtmlRaw(std::string& out);

// Converts raw CF_HTML bytes to a UTF-8 HTML fragment using the charset from
// the CF_HTML header/meta tags (UTF-8 when unspecified) and the pure CF_HTML
// parser. Exposed for unit tests; readClipboardContent() calls it.
std::string cfHtmlToUtf8(std::string_view raw);

// -- Command orchestration (Win32/Scintilla, paste_command.cpp) --------------

// Menu command "Paste as Markdown". No-op (with a log line) for non-markdown
// buffers; falls back to plain text when the clipboard has no HTML format.
void cmdPasteAsMarkdown();

// Inserts `markdownUtf8` at the current selection/caret of the active
// Scintilla in a single undo action. `eol` is the document line ending
// ("\n", "\r\n" or "\r"). Returns true when the text was inserted.
bool insertMarkdownAtSelection(std::string_view markdownUtf8, std::string_view eol);

} // namespace mn::edit
