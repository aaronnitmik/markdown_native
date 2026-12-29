#include "render/content_pipeline.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "Scintilla.h"
#include "markdown/section_split.h"
#include "npp/npp_plugin_api.h"
#include "render/scroll_sync.h"
#include "render/show_notice.h"
#include "render/status_bar.h"
#include "settings/settings_store.h"
#include "utils/debounce.h"
#include "utils/log.h"
#include "utils/str.h"
#include "webview2_controller.h"

namespace mn::render {
// MDN: preview panel window (timer pump host); declared in preview_panel.h.
HWND previewWindowHandle();
namespace {

// Timer pump for the debounce (16 ms tick — finer than the 10 ms quiet
// period, so the effective delay stays 10–26 ms as in StackEdit).
constexpr UINT_PTR kTimerId = 0x4D444E00; // "MDN\0"
constexpr UINT kTimerIntervalMs = 16;

bool g_started = false;
bool g_pageReady = false; // set by the NavigationCompleted callback
std::string g_pendingJson; // content waiting for the page to boot
ULONGLONG g_lastEditorChangeMs = 0; // WYSIWYG budget: start of the RTT window
HWND g_timerWindow = nullptr; // window the debounce/scroll timer is attached to
// MDN: buffer identity for "first render of a file". The Scintilla HWND alone
// is not enough (two tabs share a control), and comparing the TEXT is wrong
// (every keystroke changed it, making every edit instant and bypassing the
// JS 25 ms debounce).
UINT_PTR g_lastPushedBufferId = 0;
bool g_largeNoticeSent = false; // one "paused" notice per large document
// MDN: §10 full — last observed selection/caret (the 16 ms pump compares
// against these to re-render the status bar's [selection] stats without a
// text edit; SCI_GETSELECTION* has no change notification for plugins).
LRESULT g_lastSelStart = -1;
LRESULT g_lastSelEnd = -1;
LRESULT g_lastCaretPos = -1;
// MDN: audit fix (review-flash-2, item 4) — a webview death (or init failure)
// drops g_pageReady, and g_pendingJson is empty after the first boot; the
// retried page must be re-seeded with the CURRENT document on its own boot,
// otherwise the preview stays blank until the next edit.
bool g_repushOnReady = false;
// MDN: Fix 5 (review-ergo-5 blocker 3) — buffer id whose non-UTF-8 notice is
// already on screen. It is a gate against notice SPAM on every SCN_MODIFIED of
// an ANSI buffer, NOT a "once per buffer forever" latch: it is reset on every
// buffer activation (contentPipelineOnBufferActivated + the bufferChanged
// branch of pushTextToPreview), on pipeline stop/start, and after every
// successful UTF-8 render, so returning to the same ANSI buffer shows the
// notice again (the preview must never keep showing buffer B's HTML while
// buffer A is active).
UINT_PTR g_lastEncodingNoticeBufferId = 0;

// MDN: SCI_GETTEXT into a std::string. Adds the trailing NUL; we cut it.
// Truncate by the byte length Scintilla reported — strlen() truncated the
// document at an embedded NUL byte.
// npp::sciSend targets the active Scintilla view (npp_plugin_api.h).
std::string readDocumentText() {
    // MDN: audit fix (encodings) — the preview core speaks UTF-8 only
    // (AGENTS.md §13), but a Scintilla buffer can hold ANSI bytes (its
    // code page is whatever N++ / the file's encoding dialog chose).
    // Sending raw ANSI bytes made non-ASCII text render as mojibake;
    // silently converting would DESYNC every offset the protocol carries
    // (section bounds, taskToggle, selectionMapped are in SOURCE byte
    // coordinates, AGENTS.md §12) because conversion changes the byte
    // length — and a wrong taskToggle offset can corrupt the document.
    // So: refuse non-UTF-8 buffers; the caller shows the panel notice.
    // MDN: Fix 5 (review-ergo-5 minor 4) — the code-page check comes BEFORE
    // SCI_GETTEXT: copying a whole ANSI document only to throw it away wasted
    // work on every keystroke of a non-UTF-8 buffer.
    const LRESULT cp = npp::sciSend(SCI_GETCODEPAGE);
    if (cp != SC_CP_UTF8) {
        return {};
    }
    const LRESULT len = npp::sciSend(SCI_GETLENGTH);
    if (len <= 0) {
        return {};
    }
    std::string buf(static_cast<size_t>(len) + 1, '\0');
    npp::sciSend(SCI_GETTEXT, static_cast<WPARAM>(buf.size()),
                 reinterpret_cast<LPARAM>(buf.data()));
    buf.resize(static_cast<size_t>(len));
    return buf;
}

// MDN: Fix 5 (review-flash-6 blocker) — a UTF-8-codepage buffer can still
// contain INVALID UTF-8 bytes (N++ appends raw bytes on load and does not
// validate; our own paste last-resort path can too). A lenient conversion
// turns each invalid byte into U+FFFD (3 UTF-8 bytes), so every protocol
// offset would drift by 2 bytes per bad byte: a taskToggle click edits the
// wrong marker (verified live: clicking the FIRST checkbox flipped the
// SECOND). Gate on strict validity; the caller shows the notice.
bool documentTextIsRenderable(const std::string& text) {
    return utils::isValidUtf8(text);
}

UINT_PTR currentBufferId() {
    const LRESULT id = npp::nppSend(NPPM_GETCURRENTBUFFERID, 0, 0);
    return static_cast<UINT_PTR>(id);
}

// Builds and posts the setContent message.
// forceInstant: first render of a file — the JS core skips its debounces.
// forceLargeRender: user requested an on-demand render (Ctrl+S) of a document
// above kLargeFileLimitBytes.
void pushTextToPreview(bool forceInstant = false, bool forceLargeRender = false);

utils::Debounce g_debounce(kEditorChangeDebounceMs, [] { pushTextToPreview(); });

// MDN: review2-flash P1 — the status bar's Markdown half froze at creation:
// nothing re-read the editor stats on edits/buffer switches/selection
// changes. This debounce (same 10ms cadence as the preview push, cheap —
// the counters are Scintilla messages, the word scan is bounded) keeps the
// strip live on the SAME events that already reach the pipeline (see
// plugin.cpp: SCN_MODIFIED → debounce, NPPN_BUFFERACTIVATED → instant).
utils::Debounce g_statusDebounce(kEditorChangeDebounceMs, [] {
    updateMarkdownStats();
});

void pushTextToPreview(bool forceInstant, bool forceLargeRender) {
    // MDN: push regardless of panel visibility — the JS core has nothing to
    // draw when hidden, and the first paint is ready when the panel is shown.
    // Checking g_visible here breaks external NPPM_DMMSHOW (the flag only
    // tracks our own toggle command).
    // MDN: the preview renders EVERY buffer as-is; the
    // per-file switch no longer gates the preview feed (it only controls
    // the editor highlighting now).
    const ULONGLONG pushStartedMs = GetTickCount64();
    const UINT_PTR bufferId = currentBufferId();
    const bool bufferChanged =
        bufferId != g_lastPushedBufferId || g_lastPushedBufferId == 0;
    // MDN: scroll-sync layout is per buffer — a new buffer's sections have not
    // arrived yet. Invalidate the old section ranges before anything can be
    // scrolled (also covers the large-document notice below, which never
    // produces a matching sectionsChanged).
    if (bufferChanged) {
        // MDN: Fix 5 (review-ergo-5 blocker 3) — belt and braces with
        // contentPipelineOnBufferActivated(): any change of the active buffer
        // resets the non-UTF-8 notice gate, so even a buffer switch that did
        // not go through NPPN_BUFFERACTIVATED re-shows the notice instead of
        // keeping the previous buffer's preview on screen.
        g_lastEncodingNoticeBufferId = 0;
        scrollSyncOnBufferPushed(static_cast<std::uintptr_t>(bufferId));
        // MDN: audit fix (stale notice) — the "paused" notice is per
        // DOCUMENT, not global. Switching from a large buffer A to a small
        // buffer B used to keep the flag set, so a SECOND large document
        // never showed the notice (and, worse, the flag from A suppressed
        // it after returning to A via a different buffer id path).
        g_largeNoticeSent = false;
    }
    g_lastPushedBufferId = bufferId;
    std::string text = readDocumentText();
    // MDN: audit fix (encodings) — non-UTF-8 buffers return an empty text
    // from readDocumentText (see the comment there): an ANSI buffer cannot
    // be rendered without desyncing every protocol offset. Show the panel
    // notice instead of mojibake.
    // MDN: Fix 5 (review-ergo-5 blockers 1+2) — the notice is a dedicated
    // showNotice message (see render/show_notice.h), built through the
    // escaped-JSON builder: the old hand-written setContent literal with
    // sections:[] rendered an empty preview and its text was lost.
    // MDN: Fix 5 (review-ergo-5 blocker 3) — the gate is reset on every
    // buffer activation / pipeline stop / UTF-8 render (see the comment on
    // g_lastEncodingNoticeBufferId), so re-activating the same ANSI buffer
    // re-sends the notice while SCN_MODIFIED spam on that buffer does not.
    // The bufferChanged branch above also resets the gate, so any change of
    // the active buffer re-shows the notice even without the activation hook.
    if (!text.empty() && !documentTextIsRenderable(text)) {
        if (bufferId != g_lastEncodingNoticeBufferId) {
            g_lastEncodingNoticeBufferId = bufferId;
            utils::Log::info(
                "buffer is not valid UTF-8 (raw invalid bytes) — preview "
                "paused; fix the encoding and reload");
            const std::string notice = buildEncodingNoticeJson();
            if (!g_pageReady || !isWebview2Ready()) {
                g_pendingJson = notice;
            } else {
                postJsonToPreview(notice);
            }
        }
        return;
    }
    if (text.empty() && npp::sciSend(SCI_GETLENGTH) > 0 &&
        npp::sciSend(SCI_GETCODEPAGE) != SC_CP_UTF8) {
        if (bufferId != g_lastEncodingNoticeBufferId) {
            g_lastEncodingNoticeBufferId = bufferId;
            utils::Log::info(
                "buffer is not UTF-8 (cp=" +
                std::to_string(static_cast<long>(npp::sciSend(SCI_GETCODEPAGE))) +
                ") — preview paused; convert the file to UTF-8");
            const std::string notice = buildEncodingNoticeJson();
            if (!g_pageReady || !isWebview2Ready()) {
                g_pendingJson = notice;
            } else {
                postJsonToPreview(notice);
            }
        }
        return;
    }
    // MDN: above kLargeFileLimitBytes the preview renders on
    // demand only (Ctrl+S / button), never on every keystroke.
    constexpr size_t kLargeFileLimitBytes = 2 * 1024 * 1024;
    if (text.size() > kLargeFileLimitBytes && !forceLargeRender) {
        g_lastEditorChangeMs = 0;
        g_debounce.cancel();
        g_pendingJson.clear();
        if (!g_largeNoticeSent) {
            g_largeNoticeSent = true;
            utils::Log::info("large document (" + std::to_string(text.size()) +
                             " bytes) — preview feed paused; save/button required");
            // Clear the panel instead of leaving the previous buffer's HTML
            // on screen (misleading): zero sections + empty text.
            const std::string notice =
                "{\"type\":\"setContent\",\"v\":1,\"instant\":true,\"text\":\"\","
                "\"filePath\":\"\",\"preset\":\"default\",\"sections\":[]}";
            if (!g_pageReady || !isWebview2Ready()) {
                g_pendingJson = notice;
            } else {
                postJsonToPreview(notice);
            }
        }
        return;
    }
    g_largeNoticeSent = false;
    const std::vector<markdown::Section> sections =
        markdown::splitSections(text);
    // MDN: Fix 5 (review-ergo-5 blocker 3) — a successful UTF-8 render means
    // the preview no longer shows the encoding notice: clear the gate so a
    // later switch back to a non-UTF-8 buffer (even the SAME ANSI buffer
    // after converting it to UTF-8, rendering, then reopening it as ANSI)
    // shows the notice again instead of silently keeping this document.
    g_lastEncodingNoticeBufferId = 0;
    // MDN: instant is the FIRST render of THIS buffer (first push after page
    // boot, or the user switched to another buffer), NOT every edit.
    const bool instant = forceInstant || !g_pageReady || bufferChanged;
    std::string json = "{\"type\":\"setContent\",\"v\":1,\"instant\":";
    json += instant ? "true" : "false";
    json += ",\"text\":\"";
    json += jsonEscape(text);
    json += "\",\"filePath\":\"";
    json += jsonEscape(utils::wideToUtf8(npp::currentFilePath()));
    json += "\",\"preset\":\"default\",\"sections\":[";
    for (size_t i = 0; i < sections.size(); ++i) {
        if (i != 0) json += ",";
        char buf[96]{};
        snprintf(buf, sizeof(buf), "{\"id\":%zu,\"startOffset\":%lld,\"endOffset\":%lld}",
                 i, static_cast<long long>(sections[i].startOffset),
                 static_cast<long long>(sections[i].endOffset));
        json += buf;
    }
    json += "]}";

    if (!g_pageReady || !isWebview2Ready()) {
        // Page (or controller) not booted yet — hold the newest content; it
        // flushes on NavigationCompleted (contentPipelineOnPageReady).
        g_pendingJson = std::move(json);
        return;
    }
    postJsonToPreview(json);
    // MDN: WYSIWYG budget (DoD §15.3): the C++-side leg is debounce wait +
    // text snapshot + section split + JSON build + post. The JS renderMs
    // rides sectionsChanged back; this line closes the C++ half of the RTT.
    const ULONGLONG sinceEditor = (g_lastEditorChangeMs != 0)
                                       ? (pushStartedMs - g_lastEditorChangeMs)
                                       : 0;
    utils::Log::info("budget cpp-leg: debounceWaitMs=" +
                     std::to_string(sinceEditor) + " buildMs=" +
                     std::to_string(GetTickCount64() - pushStartedMs) +
                     " textBytes=" + std::to_string(text.size()));
}

void CALLBACK timerProc(HWND, UINT, UINT_PTR id, DWORD) {
    if (id != kTimerId) {
        return;
    }
    g_debounce.tick();
    // MDN: review2-flash P1 — keep the status bar's Markdown half live on
    // the same pump (see g_statusDebounce above).
    g_statusDebounce.tick();
    // MDN: §10 full — caret/selection moves do not fire SCN_MODIFIED and
    // N++ does not forward SCN_UPDATEUI to plugins (verified live: external
    // SCI_SETFIRSTVISIBLELINE produced no beNotified call). Poll the stats
    // when the selection or caret moves so the [selection] variants appear
    // without a text edit (updateMarkdownStats reads SCI_GETSELECTION*; it
    // early-outs into the same rendered string when nothing changed).
    {
        const LRESULT selStart = npp::sciSend(SCI_GETSELECTIONSTART);
        const LRESULT selEnd = npp::sciSend(SCI_GETSELECTIONEND);
        const LRESULT pos = npp::sciSend(SCI_GETCURRENTPOS);
        if (selStart != g_lastSelStart || selEnd != g_lastSelEnd ||
            pos != g_lastCaretPos) {
            g_lastSelStart = selStart;
            g_lastSelEnd = selEnd;
            g_lastCaretPos = pos;
            updateMarkdownStats();
        }
    }
    // MDN: N++ does not forward SCN_UPDATEUI to plugins (verified live:
    // external SCI_SETFIRSTVISIBLELINE produced no beNotified call). Poll
    // the editor scroll position on the same 16 ms pump — scrollSync has
    // its own 50 ms throttle + change detection, so this is at most one
    // extra SCI message per tick.
    scrollSyncOnEditorScroll();
}

} // namespace

void contentPipelineStart() {
    if (g_started) {
        return;
    }
    g_started = true;
    // MDN: Fix 5 (review-ergo-5 blocker 3) — fresh pipeline: the first
    // non-UTF-8 push must show the notice (also covers start without a
    // preceding stop in tests/tools).
    g_lastEncodingNoticeBufferId = 0;
    // MDN: NULL-window timers only fire when the caller thread pumps messages
    // through DispatchMessage; in N++'s UI thread that proved unreliable
    // (observed live: TimerProc never invoked after SCN_MODIFIED bursts).
    // A window-attached timer on our preview panel is delivered by the panel's
    // message loop instead — WM_TIMER to previewWindowHandle(). Remember the
    // EXACT window so stop kills the timer on the same handle (creating the
    // panel later used to leave the timer on the N++ window forever).
    const HWND pump = previewWindowHandle() != nullptr ? previewWindowHandle()
                                                       : npp::g_nppData._nppHandle;
    g_timerWindow = pump;
    const UINT_PTR installed = SetTimer(pump, kTimerId, kTimerIntervalMs, timerProc);
    utils::Log::info(std::string("pipeline started; timer installed=") +
                     (installed ? "ok" : "FAILED"));
}

void contentPipelineStop() {
    if (!g_started) {
        return;
    }
    g_started = false;
    g_debounce.cancel();
    if (g_timerWindow != nullptr) {
        KillTimer(g_timerWindow, kTimerId);
    }
    g_timerWindow = nullptr;
    // MDN: audit fix 2026-12-28 (P2, Flash) — the page-ready flag is a
    // cached property of the webview that contentPipelineStart owned; after
    // destroy + re-create (panel toggle) the new page must boot again before
    // pushes are allowed. Without this reset, the first push after a panel
    // re-open targeted a half-initialized webview (no host-page document yet)
    // and the webviewReady check alone could pass while g_pageReady was
    // still true from the previous incarnation.
    g_pageReady = false;
    // MDN: audit fix (review-flash-2, item 4) — a stopped pipeline has no
    // retried page to re-push into.
    g_repushOnReady = false;
    // MDN: Fix 5 (review-ergo-5 blocker 3) — the encoding-notice gate is
    // per pipeline incarnation; a restarted pipeline must be allowed to show
    // the notice for whatever buffer is active.
    g_lastEncodingNoticeBufferId = 0;
    utils::Log::info("pipeline stopped; timer killed");
}

void contentPipelineOnBufferActivated() {
    // MDN: Fix 5 (review-ergo-5 blocker 3) — called from NPPN_BUFFERACTIVATED
    // BEFORE the instant push. The static "one notice per buffer" latch let
    // A(ANSI) → B(UTF-8) → A(ANSI) keep B's. Reset the gate so every
    // activation of a non-UTF-8 buffer sends the notice again; the gate still
    // suppresses repeat notices for SCN_MODIFIED edits of the same buffer.
    g_lastEncodingNoticeBufferId = 0;
}

void contentPipelineOnEditorChanged() {
    if (!g_started) {
        return;
    }
    g_lastEditorChangeMs = GetTickCount64();
    utils::Log::info("editor changed -> debounce armed");
    g_debounce.call();
    g_statusDebounce.call();
}

void contentPipelinePushDocument(bool instant) {
    if (!g_started) {
        utils::Log::warn("pushDocument ignored: pipeline not started");
        return;
    }
    utils::Log::info(std::string("pushDocument instant=") + (instant ? "1" : "0"));
    if (instant) {
        g_debounce.cancel();
        g_statusDebounce.call();
        pushTextToPreview(true);
    } else {
        g_debounce.call();
    }
}

void contentPipelineRenderOnDemand() {
    if (!g_started) {
        return;
    }
    // MDN: Ctrl+S on a large (>2 MB) document — the on-demand render path
    // ignores the size guard for this one push. Callers gate WHICH buffers
    // reach this path (see plugin.cpp NPPN_FILESAVED — the audit fix moved
    // the markdown/size gate to the call site so export/print keep their
    // unconditional force-render).
    g_debounce.cancel();
    pushTextToPreview(true, true);
}

bool contentPipelineContentAvailable() {
    // MDN: Fix 5 (review-flash-6 major) — export/print must not operate on a
    // document the preview refused to render. The gate mirrors
    // readDocumentText + the notice checks in pushTextToPreview: empty text
    // with a non-empty non-UTF-8 buffer, or invalid UTF-8 bytes in a UTF-8
    // codepage buffer, both mean "the panel shows the encoding notice".
    const std::string text = readDocumentText();
    if (!text.empty()) {
        return utils::isValidUtf8(text);
    }
    return npp::sciSend(SCI_GETLENGTH) == 0 ||
           npp::sciSend(SCI_GETCODEPAGE) == SC_CP_UTF8;
}

void contentPipelineOnPageReady() {
    // MDN: NavigationCompleted — the JS core booted. Flush held content
    // (works both for content that arrived before the controller and for
    // content held while the page was loading).
    utils::Log::info("page ready: flushing pending content");
    g_pageReady = true;
    if (!g_pendingJson.empty() && isWebview2Ready()) {
        postJsonToPreview(g_pendingJson);
        g_pendingJson.clear();
    }
    // MDN: audit fix (review-flash-2, item 4) — after a webview death / init
    // failure the retried page booted with an empty pipeline cache: re-push
    // the current document (rebuilt from the active buffer, instant = true)
    // so a toggle-retry shows the document again before the next edit.
    // MDN: Fix 5 (review-flash-6 minor) — the repush below re-runs the
    // encoding gates; a pendingJson held from a non-UTF-8 buffer would send
    // its notice a SECOND time through this path (once flushed above, once
    // rebuilt by the repush). The gates below suppress the duplicate: the
    // notice path posts the same message idempotently, but the repush
    // rebuilds from the live buffer, so drop the held copy first.
    if (g_repushOnReady) {
        g_repushOnReady = false;
        g_pendingJson.clear();
        utils::Log::info("page ready: re-pushing current document after webview recovery");
        pushTextToPreview(true);
    }
}

void contentPipelineOnWebviewFailed() {
    // MDN: audit fix (review-flash-2, items 4/5) — the webview is gone (or
    // never booted): the old page's ready state is meaningless, and the next
    // successful boot must re-push the current document. g_pendingJson is
    // deliberately left alone: content that arrived while the page was
    // loading still flushes on the next boot.
    // MDN: review-flash-2 follow-up 3.1 — the repush goes through
    // pushTextToPreview(), which suppresses the non-UTF-8 / large-document
    // notices while their per-buffer gates are set. A fresh webview starts
    // with an empty page, so the gates must reset here or the recovered
    // panel stays blank for ANSI and >2 MB buffers until the next edit.
    g_lastEncodingNoticeBufferId = 0;
    g_largeNoticeSent = false;
    g_pageReady = false;
    g_repushOnReady = true;
    // MDN: review-smooth follow-up (item 2) — the webview restart rebuilds
    // the preview DOM from scratch, but the scroll-sync section layout was
    // only invalidated on a BUFFER change (scrollSyncOnBufferPushed). After
    // a restart the old layout stayed "valid" while the preview restarted
    // at scrollTop 0 — the editor kept pushing positions mapped through
    // stale geometry until the user scrolled the editor manually. Marking
    // the layout stale here makes the repush → sectionsChanged sequence
    // rebuild it, and the settle window in scrollSyncOnSectionsChanged
    // re-asserts the editor position into the fresh preview.
    scrollSyncOnBufferPushed(g_lastPushedBufferId);
    utils::Log::info(
        "webview unavailable: page-ready reset, current document will re-push "
        "on boot");
}

} // namespace mn::render
