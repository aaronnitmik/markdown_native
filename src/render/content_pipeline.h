// MarkdownNative — content pipeline: editor text → sections → preview.
// Owns the kEditorChangeDebounceMs debounce and the JSON
// setContent message to the WebView2 core. Text is read from the UI thread
// (Scintilla is not thread-safe); the debounced handler runs on a Win32
// timer owned by this module, which fires in the UI thread too.
#pragma once

#include <cstdint>

namespace mn::render {

// kEditorChangeDebounceMs (StackEdit editorChangeDelay).
constexpr int64_t kEditorChangeDebounceMs = 10;

// Call on SCN_MODIFIED / NPPN_GLOBALMODIFIED for a markdown buffer.
void contentPipelineOnEditorChanged();

// Call on NPPN_BUFFERACTIVATED (and after panel becomes visible).
// Instant = first render of this file: skip the debounce.
void contentPipelinePushDocument(bool instant);

// MDN: call on NPPN_BUFFERACTIVATED when the active buffer is not markdown
// (or the feature is off for it): clear the preview and show a placeholder
// instead of keeping the previous file frozen on screen (user report).
void contentPipelinePushPlaceholder(const char* reasonUtf8);

// MDN: call when the WebView2 host page finished loading — flushes content
// that arrived before the JS core booted.
void contentPipelineOnPageReady();

// Start/stop the pump. createPanel() starts it; destroyPanel() stops it.
void contentPipelineStart();
void contentPipelineStop();

} // namespace mn::render
