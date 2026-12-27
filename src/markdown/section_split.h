// MarkdownNative — splitting a document into StackEdit-style sections.
// A section starts at each ATX (#..######) or Setext (===/---) heading line
// and runs to the next heading. Section 0 covers the leading unheaded text.
// Pure logic over bytes/lines — no Notepad++/Scintilla dependency.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace mn::markdown {

struct Section {
    int64_t startOffset = 0; // byte offset in the document
    int64_t endOffset = 0;   // exclusive
    int startLine = 0;       // 0-based
    int endLine = 0;         // exclusive
};

// A Markdown heading found by the section scanner.
struct Heading {
    int line = 0;       // 0-based line of the heading text (setext: the text line)
    int level = 0;      // 1..6 (ATX hash count; setext '=' -> 1, '-' -> 2)
    int64_t offset = 0; // byte offset of the heading line start
};

// Number of lines in `text` using the same rule as splitSections()/Scintilla:
// an empty document has one line, a trailing newline starts another line.
int countLines(std::string_view text);

// Finds all ATX/Setext headings with the same fence-aware semantics that
// splitSections() uses. Used by splitSections() itself and by the fold-level
// computation (backlog P1.2) so both agree on what a heading is.
std::vector<Heading> findHeadings(std::string_view text);

// Splits `text` (UTF-8 markdown) into sections. Handles \r\n and \n. Inside
// fenced code blocks (``` or ~~~) headings are NOT recognized (fence-aware).
std::vector<Section> splitSections(std::string_view text);

} // namespace mn::markdown
