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

// Splits `text` (UTF-8 markdown) into sections. Handles \r\n and \n. Inside
// fenced code blocks (``` or ~~~) headings are NOT recognized (fence-aware).
std::vector<Section> splitSections(std::string_view text);

} // namespace mn::markdown
