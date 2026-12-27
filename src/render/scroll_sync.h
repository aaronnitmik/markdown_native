// MarkdownNative — scroll synchronization (M2-lite).
// Editor → preview leg implemented in C++: the 16 ms pipeline pump samples
// the editor scroll position and maps it through the current section layout
// into {sectionIdx, posInSection}, posted to the JS core (editorScrolled),
// throttled at kScrollThrottleMs. The JS side interpolates the preview
// scrollTop and clamps it to the maximum scroll position.
// Preview → editor leg arrives as previewScrolled messages; anti-loop via the
// "last event wins" rule + settle window (StackEdit constants).
//
// The layout is index-based: preview section i ↔ editor section i. It is
// only valid after sectionsChanged for the ACTIVE buffer arrived; a buffer
// switch marks it stale and both legs are ignored until the new layout is in.
#pragma once

#include <cstddef>
#include <cstdint>

namespace mn::render {

// Called from content_pipeline when a setContent push changes the active
// buffer (first push after page boot, tab switch). Marks the section layout
// stale so scroll events are ignored between the switch and the matching
// sectionsChanged message (otherwise the new buffer's editor lines would be
// mapped through the previous buffer's section ranges).
void scrollSyncOnBufferPushed(std::uintptr_t bufferId);

// Called from onPreviewMessage when a sectionsChanged message arrives.
// `sectionCount` is the number of preview sections the JS core reported.
// The message carries no buffer id: it is ignored when the active buffer is
// not the buffer whose content was last pushed, or when the reported section
// count no longer matches the current document (stale render). On success the
// editor-side line ranges are rebuilt from the current document text.
void scrollSyncOnSectionsChanged(size_t sectionCount);

// Called from the 16 ms pipeline pump (N++ does not forward SCN_UPDATEUI to
// plugins). Reads the editor scroll position, maps it into section
// coordinates and posts editorScrolled to the JS core.
void scrollSyncOnEditorScroll();

// Called from onPreviewMessage when a previewScrolled message arrives:
// {sectionIdx, posInSection} → editor first-visible-line, applied without
// feedback (settle window so our own editor scroll does not re-trigger).
void scrollSyncOnPreviewScrolled(int sectionIdx, double posInSection);

// True while the sync is enabled (settings toggle).
bool scrollSyncEnabled();

} // namespace mn::render
