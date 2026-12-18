#include "npp/doc_manager.h"

#include <windows.h>

#include "Notepad_plus_msgs.h"
#include "npp/npp_plugin_api.h"

namespace mn::npp {

BufferId currentBufferId() {
    return reinterpret_cast<BufferId>(nppSend(NPPM_GETCURRENTBUFFERID, 0, 0));
}

std::string documentText() {
    const HWND sci = activeScintilla();
    const auto len = static_cast<size_t>(SendMessage(sci, SCI_GETLENGTH, 0, 0));
    if (len == 0) {
        return {};
    }
    // SCI_GETCHARACTERPOINTER: valid until the next modification; copy NOW.
    const char* ptr = reinterpret_cast<const char*>(
        SendMessage(sci, SCI_GETCHARACTERPOINTER, 0, 0));
    if (ptr == nullptr) {
        return {};
    }
    return std::string(ptr, len);
}

int64_t documentLength() {
    return static_cast<int64_t>(SendMessage(activeScintilla(), SCI_GETLENGTH, 0, 0));
}

int firstVisibleLine() {
    return static_cast<int>(SendMessage(activeScintilla(), SCI_GETFIRSTVISIBLELINE, 0, 0));
}

int64_t currentPosition() {
    return static_cast<int64_t>(SendMessage(activeScintilla(), SCI_GETCURRENTPOS, 0, 0));
}

} // namespace mn::npp
