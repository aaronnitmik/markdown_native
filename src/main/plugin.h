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

// True when the editor HIGHLIGHTING is active for the current buffer
// (markdown buffer + no per-file off-switch). The preview itself renders
// every buffer; this only gates the source highlighting.
bool featureActiveForActiveBufferPublic();

// Refresh the menu checkmarks (Enable for Current File / Synchronize Scrolling)
// after a settings or buffer change.
void updateMenuChecksPublic();

} // namespace mn::main
