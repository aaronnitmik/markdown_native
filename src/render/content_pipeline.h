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

// MDN: Fix 5 (review-ergo-5 blocker 3) — call on NPPN_BUFFERACTIVATED BEFORE
// contentPipelinePushDocument(true). Resets the non-UTF-8 notice gate so
// re-activating an ANSI buffer (A → B → A) shows the notice again instead of
// leaving buffer B's preview on screen. SCN_MODIFIED edits of the active ANSI
// buffer still do not repeat the notice.
void contentPipelineOnBufferActivated();

// MDN: on-demand render of a large (> kLargeFileLimitBytes) document
// when Notepad++ sends NPPN_FILESAVED.
void contentPipelineRenderOnDemand();

// MDN: call when the WebView2 host page finished loading — flushes content
// that arrived before the JS core booted.
void contentPipelineOnPageReady();

// MDN: audit fix (review-flash-2, items 4/5) — the webview became unavailable
// (asynchronous init failure or a fatal process exit). Drops the page-ready
// flag and arranges a re-push of the CURRENT document when the retried page
// boots (contentPipelineOnPageReady): g_pendingJson was already consumed by
// the previous boot, so without the re-push the panel would stay empty until
// the next edit. The held pending content is NOT cleared here.
void contentPipelineOnWebviewFailed();

// Start/stop the pump. createPanel() starts it; destroyPanel() stops it.
void contentPipelineStart();
void contentPipelineStop();

} // namespace mn::render
