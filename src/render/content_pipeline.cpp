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

// MDN: SCI_GETTEXT into a std::string. Adds the trailing NUL; we cut it.
// npp::sciSend targets the active Scintilla view (npp_plugin_api.h).
std::string readDocumentText() {
    const LRESULT len = npp::sciSend(SCI_GETLENGTH);
    if (len <= 0) {
        return {};
    }
    std::string buf(static_cast<size_t>(len) + 1, '\0');
    npp::sciSend(SCI_GETTEXT, static_cast<WPARAM>(buf.size()),
                 reinterpret_cast<LPARAM>(buf.data()));
    buf.resize(strlen(buf.c_str()));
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

// Builds and posts the setContent message.
// instant: first render of a file — the JS core skips its debounces.
void pushTextToPreview() {
    // MDN: push regardless of panel visibility — the JS core has nothing to
    // draw when hidden, and the first paint is ready when the panel is shown.
    // Checking g_visible here breaks external NPPM_DMMSHOW (the flag only
    // tracks our own toggle command).
    // MDN: per-file feature switch: only the active markdown
    // buffer is pushed; disabled files keep their last preview untouched.
    if (!settings::featureActiveFor(npp::currentFilePath(), npp::isMarkdownBuffer())) {
        return;
    }
    const ULONGLONG pushStartedMs = GetTickCount64();
    const std::string text = readDocumentText();
    // MDN: an empty document must still be pushed — otherwise an empty .md
    // keeps showing the previous buffer's content (the early return below
    // only fits "page already shows an empty doc", which no code path
    // guarantees; the JS core renders zero sections and clears the panel).
    (void)text.empty();
    const std::vector<markdown::Section> sections =
        markdown::splitSections(text);

    const bool instant = !g_pageReady; // first push after page boot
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

utils::Debounce g_debounce(kEditorChangeDebounceMs, [] { pushTextToPreview(); });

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
    // message loop instead — WM_TIMER to previewWindowHandle().
    const HWND pump = previewWindowHandle() != nullptr ? previewWindowHandle()
                                                       : npp::g_nppData._nppHandle;
    const UINT_PTR installed = SetTimer(pump, kTimerId, kTimerIntervalMs, timerProc);
    utils::Log::info(std::string("pipeline started; timer installed=") +
                     (installed ? "ok" : "FAILED"));
}

void contentPipelineStop() {
    if (!g_started) {
        return;
    }
    g_started = false;
    const HWND pump = previewWindowHandle() != nullptr ? previewWindowHandle()
                                                       : npp::g_nppData._nppHandle;
    KillTimer(pump, kTimerId);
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
        pushTextToPreview();
    } else {
        g_debounce.call();
    }
}

void contentPipelinePushPlaceholder(const char* reasonUtf8) {
    if (!g_started) {
        return;
    }
    utils::Log::info(std::string("pushPlaceholder: ") + reasonUtf8);
    std::string json = "{\"type\":\"setPlaceholder\",\"v\":1,\"reason\":\"";
    json += jsonEscape(reasonUtf8);
    json += "\"}";
    if (!g_pageReady || !isWebview2Ready()) {
        g_pendingJson = std::move(json);
        return;
    }
    postJsonToPreview(json);
}

void contentPipelineOnPageReady() {
    // MDN: NavigationCompleted — the JS core booted. Flush held content
    // (works both for content that arrived before the controller and for
    // content held while the page was loading).
    g_pageReady = true;
    if (!g_pendingJson.empty() && isWebview2Ready()) {
        postJsonToPreview(g_pendingJson);
        g_pendingJson.clear();
    }
}

} // namespace mn::render
