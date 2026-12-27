#include "markdown/heading_folding.h"

#include "markdown/section_split.h"

namespace mn::markdown {

std::vector<int> computeFoldLevels(std::string_view text) {
    const int lineCount = countLines(text);
    std::vector<int> levels(static_cast<size_t>(lineCount), kFoldLevelBase);
    // No early return for a single-line document: "# heading" without a
    // trailing newline still opens a fold (a heading needs its header flag
    // even when it has no children yet). An empty document simply finds no
    // headings and yields the single base-level line.
    const std::vector<Heading> headings = findHeadings(text);
    if (headings.empty()) {
        return levels;
    }

    // Sweep the headings in document order. Between two headings every line
    // belongs to the section opened by the earlier heading.
    int current = 0;      // index into `headings`
    int currentLevel = 0; // 0 = no heading seen yet
    for (int line = 0; line < lineCount; ++line) {
        if (current < static_cast<int>(headings.size()) &&
            headings[static_cast<size_t>(current)].line == line) {
            currentLevel = headings[static_cast<size_t>(current)].level;
            levels[static_cast<size_t>(line)] =
                (kFoldLevelBase + (currentLevel - 1)) | kFoldLevelHeaderFlag;
            ++current;
        } else if (currentLevel > 0) {
            levels[static_cast<size_t>(line)] = kFoldLevelBase + currentLevel;
        }
    }
    return levels;
}

} // namespace mn::markdown
