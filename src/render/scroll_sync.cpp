// MarkdownNative — scroll synchronization implementation (editor ↔ preview).
// Port of the StackEdit scrollSync mapping: position inside
// the section containing the current scroll offset, linear interpolation to
// the other panel, clamp to maximum. Anti-loop: last-event-wins + settle.
#include "render/scroll_sync.h"

#include <windows.h>

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "Scintilla.h"
#include "markdown/section_split.h"
#include "npp/npp_plugin_api.h"
#include "npp/doc_manager.h"
#include "settings/settings_store.h"
#include "utils/log.h"

namespace mn::render {

// webview2_controller.h
void postJsonToPreview(const std::string& json);
bool isWebview2Ready();
// scroll_sync.h re-exported for content_pipeline's timer pump.
void scrollSyncOnEditorScroll();

namespace {

// Timing constants (StackEdit scrollSync.js).
constexpr DWORD kScrollThrottleMs = 50;
constexpr DWORD kScrollSettleMs = 100;

struct Layout {
    // Editor-side line ranges per section (from the C++ splitter, same order
    // as the sections in the last setContent push).
    std::vector<markdown::Section> editorSections;
    int editorLineCount = 0;
    // MDN: layout staleness — the layout is only valid when the sections
    // reported by the JS core belong to the ACTIVE buffer and match the
    // current document. Between a buffer switch (setContent push) and the
    // matching sectionsChanged the previous buffer's ranges must not be used.
    bool stale = true;
    UINT_PTR bufferId = 0;
};

Layout g_layout;
ULONGLONG g_lastEditorPushMs = 0;
ULONGLONG g_lastPreviewApplyMs = 0;
ULONGLONG g_previewSettleUntilMs = 0;
bool g_applyingPreviewScroll = false;
int g_lastEditorFirstVisible = -1; // change detection for the 16 ms poll

// Maps the editor first-visible-line into section coordinates.
// Returns false when no mapping is possible (empty layout).
bool editorToSectionCoords(int firstVisibleLine, int linesOnScreen,
                           int* sectionIdx, double* posInSection) {
    if (g_layout.editorSections.empty()) {
        return false;
    }
    // MDN: sync the FIRST VISIBLE LINE, not "a third of the screen down".
    // StackEdit anchored a third of the viewport down because both of its
    // panes were pixel-based; here the editor anchor is in LINES and the
    // preview anchor in PIXELS, so "a third of the editor screen" and
    // "a third of the preview screen" are DIFFERENT document points — the
    // asymmetric offsets stacked up and the preview never returned to the
    // top when the editor scrolled back (with the editor on
    // line 0 the first anchor sat ~9 lines into section 0, posInSection
    // ≈ 0.39, and the preview stayed scrolled deep into the document).
    const int anchorLine = firstVisibleLine;
    (void)linesOnScreen;
    const size_t count = g_layout.editorSections.size();
    for (size_t i = 0; i < count; ++i) {
        const auto& s = g_layout.editorSections[i];
        if (anchorLine < s.endLine || i + 1 == count) {
            const int startLine = s.startLine;
            const int heightLines = s.endLine - startLine;
            double pos = 0.0;
            if (heightLines > 0) {
                pos = static_cast<double>(anchorLine - startLine) / heightLines;
            }
            if (pos < 0.0) pos = 0.0;
            if (pos > 1.0) pos = 1.0;
            *sectionIdx = static_cast<int>(i);
            *posInSection = pos;
            return true;
        }
    }
    return false;
}

// Maps {sectionIdx, posInSection} from the preview back to an editor
// first-visible-line. Returns false when no mapping is possible.
bool sectionCoordsToEditorLine(int sectionIdx, double posInSection,
                                int* firstVisibleLine, int linesOnScreen) {
    (void)linesOnScreen; // MDN: kept for symmetry; the anchor is the line itself
    if (sectionIdx < 0 || static_cast<size_t>(sectionIdx) >= g_layout.editorSections.size()) {
        return false;
    }
    const auto& s = g_layout.editorSections[static_cast<size_t>(sectionIdx)];
    const int heightLines = s.endLine - s.startLine;
    const double anchor = s.startLine + posInSection * heightLines;
    // MDN: symmetric with the editor→preview leg — the anchor IS the target
    // first-visible line (no viewport-third compensation; see
    // editorToSectionCoords).
    int line = static_cast<int>(std::lround(anchor));
    if (line < 0) line = 0;
    if (line > g_layout.editorLineCount) line = g_layout.editorLineCount;
    *firstVisibleLine = line;
    return true;
}

int editorLinesOnScreen() {
    const LRESULT lines = npp::sciSend(SCI_LINESONSCREEN);
    return lines > 0 ? static_cast<int>(lines) : 0;
}

} // namespace

void scrollSyncOnBufferPushed(std::uintptr_t bufferId) {
    // MDN: a new buffer was pushed to the preview. Its sectionsChanged has
    // not arrived yet — ignore both scroll legs until it does (the new
    // buffer's first-visible-line must not be mapped through the previous
    // buffer's section ranges). Clearing the change detector guarantees the
    // editor→preview leg reports once the layout is valid again.
    g_layout.stale = true;
    g_layout.bufferId = static_cast<UINT_PTR>(bufferId);
    g_lastEditorFirstVisible = -1;
    g_applyingPreviewScroll = false;
}

void scrollSyncOnSectionsChanged(size_t sectionCount) {
    const bool wasStale = g_layout.stale;
    // MDN: the sectionsChanged message carries no buffer id. The active
    // buffer may have changed since the content was pushed (tab switch while
    // the render was in flight) — then the reported layout belongs to another
    // buffer and must be ignored; the layout stays stale.
    const UINT_PTR active = reinterpret_cast<UINT_PTR>(npp::currentBufferId());
    if (g_layout.bufferId == 0 || active != g_layout.bufferId) {
        g_layout.stale = true;
        return;
    }
    // MDN: re-split the CURRENT document for the editor→preview ranges and
    // require the preview section count to match — a mismatch means the
    // message describes an older render (or the document changed under it)
    // and index-based interpolation would be wrong. Stay stale until a
    // matching sectionsChanged arrives.
    const std::string text = npp::documentText();
    std::vector<markdown::Section> sections = markdown::splitSections(text);
    if (sections.size() != sectionCount) {
        g_layout.stale = true;
        return;
    }
    g_layout.editorSections = std::move(sections);
    g_layout.editorLineCount = static_cast<int>(
        npp::sciSend(SCI_GETLINECOUNT));
    g_layout.stale = false;
    if (wasStale) {
        // MDN: right after a stale layout recovers (buffer switch, stale
        // render) the preview may still deliver scroll events caused by the
        // DOM being replaced. Give the editor→preview leg one settle window
        // to re-assert the editor position first, so the preview cannot pull
        // the freshly activated buffer's editor to the old scroll position.
        g_previewSettleUntilMs = GetTickCount64() + kScrollSettleMs;
    }
}

void scrollSyncOnEditorScroll() {
    if (!scrollSyncEnabled() || !isWebview2Ready()) {
        return;
    }
    // MDN: no usable layout yet (buffer switch / stale render) — the preview
    // would be scrolled to a position from the previous buffer's geometry.
    if (g_layout.stale) {
        return;
    }
    const ULONGLONG now = GetTickCount64();
    // Anti-loop: ignore editor scroll events that we just caused ourselves.
    if (g_applyingPreviewScroll &&
        now - g_lastPreviewApplyMs < kScrollSettleMs) {
        return;
    }
    // Throttle (kScrollThrottleMs = 50).
    if (now - g_lastEditorPushMs < kScrollThrottleMs) {
        return;
    }
    // MDN: change detection — the 16 ms pump calls this constantly; only
    // post when the first visible line actually moved (a static document
    // must not produce editorScrolled traffic).
    const int firstVisible = npp::firstVisibleLine();
    if (firstVisible == g_lastEditorFirstVisible && !g_layout.editorSections.empty()) {
        return;
    }
    g_lastEditorFirstVisible = firstVisible;
    g_lastEditorPushMs = now;

    const int lines = editorLinesOnScreen();
    int sectionIdx = 0;
    double pos = 0.0;
    if (!editorToSectionCoords(firstVisible, lines, &sectionIdx, &pos)) {
        return;
    }
    char json[128]{};
    snprintf(json, sizeof(json),
             "{\"type\":\"editorScrolled\",\"v\":1,\"sectionIdx\":%d,\"posInSection\":%.4f}",
             sectionIdx, pos);
    postJsonToPreview(json);
    utils::Log::info(std::string("scroll-sync -> preview: section=") +
                     std::to_string(sectionIdx) + " pos=" + std::to_string(pos));
}

void scrollSyncOnPreviewScrolled(int sectionIdx, double posInSection) {
    if (!scrollSyncEnabled()) {
        return;
    }
    // MDN: same guard as editor→preview: a preview scroll from the old
    // buffer's layout must not move the newly activated buffer's editor.
    if (g_layout.stale) {
        return;
    }
    // MDN: settle window after a stale layout recovers (see
    // scrollSyncOnSectionsChanged): the editor→preview leg re-asserts the
    // editor position before the preview may drive the editor again.
    if (GetTickCount64() < g_previewSettleUntilMs) {
        return;
    }
    const int lines = editorLinesOnScreen();
    int targetLine = 0;
    if (!sectionCoordsToEditorLine(sectionIdx, posInSection, &targetLine, lines)) {
        return;
    }
    const int currentFirst = npp::firstVisibleLine();
    if (targetLine == currentFirst) {
        return; // nothing to do
    }
    // Guard: our editor scroll raises SCN_UPDATEUI; the settle window keeps
    // the editor→preview leg quiet so the loop breaks (StackEdit's approach).
    g_applyingPreviewScroll = true;
    g_lastPreviewApplyMs = GetTickCount64();
    npp::sciSend(SCI_SETFIRSTVISIBLELINE, static_cast<WPARAM>(targetLine));
    utils::Log::info("scroll-sync -> editor: firstVisible=" + std::to_string(targetLine));
}

bool scrollSyncEnabled() {
    return settings::current().scrollSyncEnabled;
}

} // namespace mn::render
