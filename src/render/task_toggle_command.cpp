// MarkdownNative — task-list checkbox click (M4, AGENTS.md §5.6).
//
// The preview posts taskToggle{offset, checked} where `offset` points at the
// '[' of the "[ ]"/"[x]" marker (UTF-8 byte offset in source coordinates).
// The C++ side validates the byte at offset+1 (' ', 'x' or 'X'), then flips
// it inside one undo action (SCI_TARGET* + SCI_BEGINUNDOACTION).
#include "render/task_toggle_command.h"

#include <string>

#include "Scintilla.h"
#include "npp/npp_plugin_api.h"
#include "render/task_toggle.h"
#include "utils/log.h"

namespace mn::render {

namespace {

// Flips the task marker: ' ' ↔ 'x'. Returns the replacement char or '\0'
// when the current byte is not a valid task marker state.
char flippedMarkerState(char current) {
    if (current == ' ') return 'x';
    if (current == 'x' || current == 'X') return ' ';
    return '\0';
}

} // namespace

void applyTaskToggle(std::uint64_t offset, bool checked) {
    try {
        // Gate: only Markdown buffers get edited from the preview (same rule
        // as the other editing commands, AGENTS.md §11).
        if (!npp::isMarkdownBuffer()) {
            utils::Log::warn("taskToggle: ignored (not a markdown buffer)");
            return;
        }
        if (npp::activeScintilla() == nullptr) {
            utils::Log::warn("taskToggle: no active Scintilla");
            return;
        }
        if (npp::sciSend(SCI_GETREADONLY) != 0) {
            utils::Log::warn("taskToggle: document is read-only");
            return;
        }

        // Sanity: offset must be inside the document (byte coordinates; the
        // marker itself is "[ ]"/"[x]" so offset+1 must also be valid).
        const LRESULT lengthRaw = npp::sciSend(SCI_GETLENGTH);
        if (lengthRaw < 0) {
            utils::Log::error("taskToggle: SCI_GETLENGTH failed");
            return;
        }
        const std::uint64_t length = static_cast<std::uint64_t>(lengthRaw);
        if (offset + 2 >= length) {
            utils::Log::warn("taskToggle: offset " + std::to_string(offset) +
                             " outside document (length " + std::to_string(length) + ")");
            return;
        }

        // Validate the marker byte BEFORE editing: the JS side computed the
        // offset from the same text it rendered, but the document may have
        // changed since (typing between click and message delivery is rare
        // but possible; a stale offset must never corrupt the document).
        const LRESULT currentRaw = npp::sciSend(SCI_GETCHARAT, static_cast<WPARAM>(offset + 1));
        const char current = static_cast<char>(currentRaw & 0xFF);
        const char replacement = checked ? 'x' : ' ';
        if (flippedMarkerState(current) == '\0' || current == replacement) {
            // Not a task marker (or already in the target state) — refuse to
            // edit and let the re-render fix any visual drift.
            utils::Log::warn("taskToggle: byte at offset+1 is '" + std::string(1, current) +
                             "', not a task marker; edit refused");
            return;
        }

        npp::sciSend(SCI_BEGINUNDOACTION);
        npp::sciSend(SCI_SETTARGETRANGE, static_cast<WPARAM>(offset + 1),
                     static_cast<LPARAM>(offset + 2));
        const LRESULT replaced = npp::sciSend(SCI_REPLACETARGET, 1,
                                             reinterpret_cast<LPARAM>(&replacement));
        npp::sciSend(SCI_ENDUNDOACTION);
        if (replaced < 0) {
            utils::Log::error("taskToggle: SCI_REPLACETARGET failed");
            return;
        }
        utils::Log::info("taskToggle: marker at byte " + std::to_string(offset) +
                         " -> " + (checked ? "[x]" : "[ ]"));
    } catch (...) {
        utils::Log::error("applyTaskToggle: exception swallowed");
    }
}

} // namespace mn::render
