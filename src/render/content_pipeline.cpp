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

// MDN: SCI_GETTEXT into a std::string. Adds the trailing NUL; we cut it.
// Truncate by the byte length Scintilla reported — strlen() truncated the
// document at an embedded NUL byte.
// npp::sciSend targets the active Scintilla view (npp_plugin_api.h).
std::string readDocumentText() {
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

// Escapes a UTF-8 string for embedding in a JSON string literal.
// Local fallback when utils/json_escape.h is absent (M1 keeps the file
// count low; the escaping rule is identical).
std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (const char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char tmp[8]{};
                snprintf(tmp, sizeof(tmp), "\\u%04x", c);
                out += tmp;
            } else {
                out += c;
            }
        }
    }
    return out;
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
    utils::Log::info("pipeline stopped; timer killed");
}

void contentPipelineOnEditorChanged() {
    if (!g_started) {
        return;
    }
    g_lastEditorChangeMs = GetTickCount64();
    utils::Log::info("editor changed -> debounce armed");
    g_debounce.call();
}

void contentPipelinePushDocument(bool instant) {
    if (!g_started) {
        utils::Log::warn("pushDocument ignored: pipeline not started");
        return;
    }
    utils::Log::info(std::string("pushDocument instant=") + (instant ? "1" : "0"));
    if (instant) {
        g_debounce.cancel();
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
}

} // namespace mn::render
