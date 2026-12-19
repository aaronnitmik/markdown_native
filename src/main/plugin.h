// MarkdownNative — plugin entry points.
// Export order fixed by the Notepad++ plugin loader:
// isUnicode -> setInfo -> getName -> getFuncsArray -> beNotified -> messageProc.
#pragma once

#include <windows.h>

#include "PluginInterface.h"

namespace mn::main {

// Menu command callbacks (FuncItem targets).
void cmdTogglePreview();
void cmdEnableForCurrentFile();
void cmdToggleScrollSync();
void cmdAbout();

// FuncItem array shared with getFuncsArray; lives for the plugin lifetime.
FuncItem* funcItems();
int funcItemCount();

// Index of the toggle command in the FuncItem array (used as dlgID).
int togglePreviewFuncIndex();

// True when the plugin features (preview feed + highlighting) are active for
// the current buffer (per-file override or the automatic .md default).
bool featureActiveForActiveBufferPublic();

// Refresh the menu checkmarks (Enable for Current File / Synchronize Scrolling)
// after a settings or buffer change.
void updateMenuChecksPublic();

} // namespace mn::main
