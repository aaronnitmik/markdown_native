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

// MDN: Fix 5 (review-flash-6 major) — true when the ACTIVE buffer passed the
// pipeline's encoding gates (UTF-8 codepage AND valid UTF-8 bytes) and would
// render right now. Export/print commands call this to refuse a document
// export when the preview is showing the encoding notice instead: without the
// check, export would write the notice text as a "document", and a deferred
// print would fire on the NEXT sectionsChanged of any other buffer.
bool contentPipelineContentAvailable();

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
