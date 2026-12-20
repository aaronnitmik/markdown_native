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

// Flip the host-restore guard in cmdTogglePreview (called from NPPN_READY).
// Before this, cmdTogglePreview only acts when our INI says the panel was
// visible — N++ itself calls the toggle before NPPN_READY to restore a
// config.xml PluginDlg marked isVisible="yes".
void markReady();

} // namespace mn::main
