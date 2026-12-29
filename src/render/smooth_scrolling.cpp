// MDN: review-smooth follow-up (item 6) — the smooth-scrolling browser
// switch as a pure mapping, separated from the COM plumbing so it can be
// unit-tested (tests/cpp/test_auto_show.cpp). The body lives here (not in
// webview2_controller.cpp) because mdn_core — the static library the unit
// tests link — must not drag in the whole WebView2 + panel machinery; this
// TU has no dependencies beyond the declaration itself.
//
// Mapping: enabled -> --enable-smooth-scrolling, disabled -> the explicit
// OFF switch. Passing NEITHER leaves the WebView2 default, which follows
// the OS "Animate controls and elements" setting — the toggle must be
// explicit so the plugin menu always wins.

#include "render/webview2_controller.h"

namespace mn::render {

const wchar_t* browserArgumentsForSmoothScrolling(bool smoothScrollingEnabled) {
    return smoothScrollingEnabled ? L"--enable-smooth-scrolling"
                                  : L"--disable-smooth-scrolling";
}

} // namespace mn::render
