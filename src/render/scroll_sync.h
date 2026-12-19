// MarkdownNative — scroll synchronization (M2-lite).
// Editor → preview leg implemented in C++: SCN_UPDATEUI(V_SCROLL) is mapped
// through the current section layout into {sectionIdx, posInSection} and
// posted to the JS core (editorScrolled message), throttled at
// kScrollThrottleMs. The JS side interpolates the preview scrollTop.
// Preview → editor leg arrives as previewScrolled messages; anti-loop via
// the "last event wins" rule + settle window (constants in preview/src/core).
#pragma once

namespace mn::render {

// Current section layout as reported by the JS core (sectionsChanged):
// section id (index) + pixel height in the preview. Used by the editor→preview
// mapping to compute {sectionIdx, posInSection}.
struct SectionGeometry {
    int id = 0;
    int heightPixels = 0;
};

// Called from onPreviewMessage when a sectionsChanged message arrives
// (keeps the mapping fresh; cheap — one small vector swap).
void scrollSyncOnSectionsChanged(const int* ids, const int* heights, size_t count);

// Called from beNotified on SCN_UPDATEUI with SC_UPDATE_V_SCROLL for an
// active markdown buffer. Reads the editor scroll position, maps it into
// section coordinates and posts editorScrolled to the JS core.
void scrollSyncOnEditorScroll();

// Called from onPreviewMessage when a previewScrolled message arrives:
// {sectionIdx, posInSection} → editor first-visible-line, applied without
// feedback (guard window so our own editor scroll does not re-trigger).
void scrollSyncOnPreviewScrolled(int sectionIdx, double posInSection);

// True while the sync is enabled (settings toggle).
bool scrollSyncEnabled();

} // namespace mn::render
