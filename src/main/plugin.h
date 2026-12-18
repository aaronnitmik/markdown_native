// MarkdownNative — plugin entry points.
// Export order fixed by the Notepad++ plugin loader:
// isUnicode -> setInfo -> getName -> getFuncsArray -> beNotified -> messageProc.
#pragma once

#include <windows.h>

#include "PluginInterface.h"

namespace mn::main {

// Menu command callbacks (FuncItem targets).
void cmdTogglePreview();
void cmdAbout();

// FuncItem array shared with getFuncsArray; lives for the plugin lifetime.
FuncItem* funcItems();
int funcItemCount();

// Index of the toggle command in the FuncItem array (used as dlgID).
int togglePreviewFuncIndex();

} // namespace mn::main
