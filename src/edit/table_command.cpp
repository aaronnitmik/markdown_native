// MarkdownNative — "Format Table" command (Win32/Scintilla side).
//
// Reads the active document through Scintilla, runs the pure GFM table logic
// from edit/table_format.cpp and replaces the table block in one undo action
// (SCI_TARGET* inside SCI_BEGINUNDOACTION/SCI_ENDUNDOACTION).
#include "edit/table_command.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "Scintilla.h"
#include "edit/table_format.h"
#include "npp/npp_plugin_api.h"
#include "utils/log.h"

namespace mn::edit {
namespace {

// Scoped SCI_BEGINUNDOACTION / SCI_ENDUNDOACTION pair (same pattern as
// edit/paste_command.cpp): the whole table replacement is one undo step.
class UndoActionGuard {
public:
    explicit UndoActionGuard(bool active) : m_active(active) {
        if (m_active) {
            npp::sciSend(SCI_BEGINUNDOACTION);
        }
    }
    ~UndoActionGuard() {
        if (m_active) {
            npp::sciSend(SCI_ENDUNDOACTION);
        }
    }
    UndoActionGuard(const UndoActionGuard&) = delete;
    UndoActionGuard& operator=(const UndoActionGuard&) = delete;

private:
    bool m_active;
};

// Reads the whole active document as UTF-8 bytes using the non-deprecated
// SCI_GETTEXTRANGEFULL (the old SCI_GETTEXTRANGE is not used, AGENTS.md §9).
// Returns false on failure or an empty document.
bool readDocumentText(std::string& out) {
    out.clear();
    const LRESULT lengthRaw = npp::sciSend(SCI_GETLENGTH);
    if (lengthRaw <= 0) {
        return false;
    }
    const Sci_Position length = static_cast<Sci_Position>(lengthRaw);
    std::string buffer(static_cast<std::size_t>(length) + 1, '\0');
    Sci_TextRangeFull range{};
    range.chrg.cpMin = 0;
    range.chrg.cpMax = length;
    range.lpstrText = buffer.data();
    const LRESULT copied = npp::sciSend(SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
    if (copied < 0) {
        return false;
    }
    buffer.resize(static_cast<std::size_t>(length));
    out = std::move(buffer);
    return true;
}

} // namespace

void cmdFormatTable() {
    try {
        // Gate: only Markdown buffers (AGENTS.md §11, same rule as the other
        // editing commands).
        if (!npp::isMarkdownBuffer()) {
            utils::Log::info("format table: skipped (not a markdown buffer)");
            return;
        }
        if (npp::activeScintilla() == nullptr) {
            return;
        }
        if (npp::sciSend(SCI_GETREADONLY) != 0) {
            utils::Log::warn("format table: document is read-only");
            return;
        }

        // Cursor, or the start of the selection, decides the table: a caret or
        // selection start anywhere in a table block reformats that block.
        const LRESULT selectionStartRaw = npp::sciSend(SCI_GETSELECTIONSTART);
        if (selectionStartRaw < 0) {
            utils::Log::error("format table: SCI_GETSELECTIONSTART failed");
            return;
        }
        std::string text;
        if (!readDocumentText(text)) {
            utils::Log::info("format table: empty document");
            return;
        }
        const std::size_t cursorOffset = static_cast<std::size_t>(selectionStartRaw);

        const std::optional<TableFormatEdit> edit = formatTableAtCursor(text, cursorOffset);
        if (!edit) {
            utils::Log::info("format table: no GFM table at cursor");
            return;
        }

        // Already formatted: do not touch the document, so pressing the command
        // twice does not add an empty undo step. The caret still moves to its
        // mapped position inside the (unchanged) table.
        const std::string_view original =
            std::string_view(text).substr(edit->startOffset, edit->endOffset - edit->startOffset);
        if (original == edit->replacement) {
            std::size_t caret = edit->mappedCursorOffset;
            if (caret > text.size()) {
                caret = edit->startOffset;
            }
            npp::sciSend(SCI_SETSEL, static_cast<WPARAM>(caret), static_cast<LPARAM>(caret));
            npp::sciSend(SCI_SCROLLCARET);
            utils::Log::info("format table: table already formatted");
            return;
        }

        UndoActionGuard undoGuard(true);
        npp::sciSend(SCI_SETTARGETRANGE, static_cast<WPARAM>(edit->startOffset),
                     static_cast<LPARAM>(edit->endOffset));
        const LRESULT replaced = npp::sciSend(
            SCI_REPLACETARGET, static_cast<WPARAM>(edit->replacement.size()),
            reinterpret_cast<LPARAM>(edit->replacement.data()));
        if (replaced < 0) {
            utils::Log::error("format table: SCI_REPLACETARGET failed");
            return;
        }
        // Keep the caret on the same row/cell when the replacement length
        // matches; otherwise park it at the start of the reformatted block.
        std::size_t caret = edit->startOffset;
        if (static_cast<std::size_t>(replaced) == edit->replacement.size()) {
            caret = edit->mappedCursorOffset;
        }
        const std::size_t newDocumentSize = text.size() - (edit->endOffset - edit->startOffset) +
                                            static_cast<std::size_t>(replaced);
        if (caret > newDocumentSize) {
            caret = edit->startOffset;
        }
        npp::sciSend(SCI_SETSEL, static_cast<WPARAM>(caret), static_cast<LPARAM>(caret));
        npp::sciSend(SCI_SCROLLCARET);
        utils::Log::info("format table: reformatted block (" +
                         std::to_string(edit->endOffset - edit->startOffset) + " -> " +
                         std::to_string(edit->replacement.size()) + " bytes)");
    } catch (...) {
        utils::Log::error("cmdFormatTable: exception swallowed");
    }
}

} // namespace mn::edit
