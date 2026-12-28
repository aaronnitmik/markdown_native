// MarkdownNative — task-list checkbox click (M4, AGENTS.md §5.6).
//
// The preview posts taskToggle{offset, checked} where `offset` points at the
// '[' of the "[ ]"/"[x]" marker (UTF-8 byte offset in source coordinates).
// The C++ side validates the full three-byte marker "[<state>]" before
// flipping the state byte inside one undo action (SCI_TARGET* +
// SCI_BEGINUNDOACTION). A stale or forged offset can never corrupt the
// document: all three bytes must match the marker grammar.
#include "render/task_toggle_command.h"

#include <string>

#include "Scintilla.h"
#include "npp/npp_plugin_api.h"
#include "render/task_toggle.h"
#include "utils/log.h"

namespace mn::render {

namespace {

// MDN: taskToggleShouldApply — pure decision table for the marker edit:
// valid triple + NOT already in the target state. Kept next to the command
// so the no-op cases ([x]+checked, [ ]+unchecked) are testable without
// Scintilla (review follow-up, was an untestable inline condition).

} // namespace

bool taskToggleShouldApply(char openBracket, char state, char closeBracket, bool checked) {
    if (!isTaskMarkerTriple(openBracket, state, closeBracket)) {
        return false;
    }
    // State comparison, not byte comparison: "[X]" + checked=true is a
    // no-op (the item IS done) even though the byte differs ('X' vs 'x').
    const bool done = state != ' ';
    return done != checked;
}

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

        // Sanity: offset must be inside the document (byte coordinates) with
        // room for the full three-byte marker "[ ]"/"[x]". Written as
        // subtraction — `offset + 2` would overflow for offset near
        // UINT64_MAX and pass the check (audit 2026-12-28, both models).
        const LRESULT lengthRaw = npp::sciSend(SCI_GETLENGTH);
        if (lengthRaw < 0) {
            utils::Log::error("taskToggle: SCI_GETLENGTH failed");
            return;
        }
        const std::uint64_t length = static_cast<std::uint64_t>(lengthRaw);
        if (!isValidTaskMarkerRange(offset, length)) {
            utils::Log::warn("taskToggle: offset " + std::to_string(offset) +
                             " outside document (length " + std::to_string(length) + ")");
            return;
        }

        // Validate the FULL marker before editing: the JS side computed the
        // offset from the same text it rendered, but the document may have
        // changed since (typing between click and message delivery is rare
        // but possible; a stale offset must never corrupt the document).
        // Checking only offset+1 would let "a x b" prose pass and get its
        // space clobbered — all three bytes must match "[<state>]".
        const char openBracket = static_cast<char>(
            npp::sciSend(SCI_GETCHARAT, static_cast<WPARAM>(offset)) & 0xFF);
        const char current = static_cast<char>(
            npp::sciSend(SCI_GETCHARAT, static_cast<WPARAM>(offset + 1)) & 0xFF);
        const char closeBracket = static_cast<char>(
            npp::sciSend(SCI_GETCHARAT, static_cast<WPARAM>(offset + 2)) & 0xFF);
        const char replacement = checked ? 'x' : ' ';
        if (!taskToggleShouldApply(openBracket, current, closeBracket, checked)) {
            // Not a task marker (or already in the target state) — refuse to
            // edit and let the re-render fix any visual drift.
            utils::Log::warn("taskToggle: bytes at offset are not a task marker "
                             "(or already in target state) ('" +
                             std::string(1, openBracket) + std::string(1, current) +
                             std::string(1, closeBracket) + "'); edit refused");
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
