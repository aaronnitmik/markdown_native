// MarkdownNative — scroll synchronization implementation (editor ↔ preview).
// Port of the StackEdit scrollSync mapping: position inside
// the section containing the current scroll offset, linear interpolation to
// the other panel, clamp to maximum. Anti-loop: last-event-wins + settle.
#include "render/scroll_sync.h"

#include <windows.h>

#include <cmath>
#include <string>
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
    std::vector<SectionGeometry> sections;
    // Editor-side line ranges per section (from the C++ splitter, same order
    // as the sections in the last setContent push).
    std::vector<markdown::Section> editorSections;
    int editorLineCount = 0;
};

Layout g_layout;
ULONGLONG g_lastEditorPushMs = 0;
ULONGLONG g_lastPreviewApplyMs = 0;
bool g_applyingPreviewScroll = false;
int g_lastEditorFirstVisible = -1; // change detection for the 16 ms poll

// Maps the editor first-visible-line into section coordinates.
// Returns false when no mapping is possible (empty layout).
bool editorToSectionCoords(int firstVisibleLine, int linesOnScreen,
                           int* sectionIdx, double* posInSection) {
    if (g_layout.sections.empty() || g_layout.editorSections.empty()) {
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

void scrollSyncOnSectionsChanged(const int* ids, const int* heights, size_t count) {
    g_layout.sections.clear();
    g_layout.sections.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        g_layout.sections.push_back(SectionGeometry{ids[i], heights[i]});
    }
    // MDN: refresh the editor-side line ranges to match — the split of the
    // CURRENT document (same order the JS side reports its sections).
    const std::string text = npp::documentText();
    g_layout.editorSections = markdown::splitSections(text);
    g_layout.editorLineCount = static_cast<int>(
        npp::sciSend(SCI_GETLINECOUNT));
}

void scrollSyncOnEditorScroll() {
    if (!scrollSyncEnabled() || !isWebview2Ready()) {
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
    if (firstVisible == g_lastEditorFirstVisible && !g_layout.sections.empty()) {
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
