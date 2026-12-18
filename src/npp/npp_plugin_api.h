// MarkdownNative — thin wrappers over the Notepad++ plugin API.
// Only vendored headers are the source of truth for signatures.
#pragma once

#include <windows.h>

#include <string>

#include "PluginInterface.h"

namespace mn::npp {

// Global NppData set once in setInfo(). Never null while the plugin runs.
extern NppData g_nppData;

// True when the current buffer looks like Markdown (extension or language).
bool isMarkdownBuffer();

// Full path of the current file (empty on failure).
std::wstring currentFilePath();

// Active Scintilla handle (main or second view).
HWND activeScintilla();

// Plugin config directory: %NPP config%\plugins\Config\MarkdownNative (created).
std::wstring pluginConfigDir();

// Send a message to the Notepad++ window.
inline LRESULT nppSend(UINT msg, WPARAM wParam = 0, LPARAM lParam = 0) {
    return SendMessage(g_nppData._nppHandle, msg, wParam, lParam);
}

// Send a message to the active Scintilla.
inline LRESULT sciSend(UINT msg, WPARAM wParam = 0, LPARAM lParam = 0) {
    return SendMessage(activeScintilla(), msg, wParam, lParam);
}

} // namespace mn::npp
