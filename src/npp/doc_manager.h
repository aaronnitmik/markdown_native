// MarkdownNative — buffer/document helpers on top of the N++ API.
#pragma once

#include <cstdint>
#include <string>

namespace mn::npp {

// UptrT is the buffer id type in the N++ API (void* / pointer-sized).
using BufferId = void*;

// Current buffer id (null on failure).
BufferId currentBufferId();

// Full text of the active Scintilla document (UTF-8). The character pointer is
// copied immediately — it is only valid until the next modification.
std::string documentText();

// Total document length in bytes.
int64_t documentLength();

// First visible line (0-based) of the active Scintilla.
int firstVisibleLine();

// Current caret position (byte offset).
int64_t currentPosition();

} // namespace mn::npp
