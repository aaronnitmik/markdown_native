// Unit tests for the Auto-show Preview policy (backlog P1.3).
#include <gtest/gtest.h>

#include <windows.h>

#include <string>

#include "settings/settings_store.h"

#include "render/webview2_controller.h"

namespace mn::settings {

TEST(AutoShow, SettingDefaultsToOff) {
    const Settings defaults{};
    EXPECT_FALSE(defaults.autoShowPreview);
}

TEST(AutoShow, DecisionTableAllEightCombinations) {
    struct Row {
        bool isMarkdown;
        bool setting;
        bool visible;
        bool expected;
    };
    const Row rows[] = {
        {false, false, false, false},
        {false, false, true, false},
        {false, true, false, false},
        {false, true, true, false},
        {true, false, false, false},
        {true, false, true, false},
        {true, true, false, true},
        {true, true, true, false},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(::testing::Message()
                     << "isMarkdown=" << row.isMarkdown << " setting=" << row.setting
                     << " visible=" << row.visible);
        EXPECT_EQ(shouldAutoShow(row.isMarkdown, row.setting, row.visible), row.expected);
    }
}

TEST(SmoothScrolling, SettingDefaultsToOn) {
    const Settings defaults{};
    EXPECT_TRUE(defaults.smoothScrollingEnabled);
}

// MDN: review-smooth follow-up (item 6) — browser-switch mapping test.
// Lives in this file next to the other smooth-scrolling tests but needs the
// mn::render namespace, so it sits outside the mn::settings block above.
}

namespace mn::render {

// MDN: review-smooth follow-up (item 6) — the browser-switch mapping must
// be explicit in BOTH directions: an empty switch would silently leave the
// OS "Animate controls and elements" default in charge and the menu toggle
// would stop winning. Both the WebView2 build and the no-WebView2 stub
// compile this signature; only the WebView2 build returns real switches,
// so the value assertions run only when the vendored SDK headers were found
// (MDN_HAS_WEBVIEW2). The stub returns L"" and skips them.
TEST(SmoothScrolling, BrowserArgumentsMapping) {
    const wchar_t* enabled = browserArgumentsForSmoothScrolling(true);
    const wchar_t* disabled = browserArgumentsForSmoothScrolling(false);
    EXPECT_NE(enabled, nullptr);
    EXPECT_NE(disabled, nullptr);
#ifdef MDN_HAS_WEBVIEW2
    EXPECT_STREQ(enabled, L"--enable-smooth-scrolling");
    EXPECT_STREQ(disabled, L"--disable-smooth-scrolling");
#else
    // Stub build: the mapping is compiled out; nothing to assert beyond
    // the non-null returns above.
#endif
}

} // namespace mn::render

namespace mn::settings {

// MDN: review-smooth item 3 (Ergo) — the toggle must survive an INI
// round-trip: absent key falls back to ON, a saved OFF reloads as OFF.
// load/save need no Notepad++; the INI file is created by save().
// The scratch dir sits next to the test binary, not in %TEMP%: the
// sandboxed CI/dev environment may deny writes outside the workspace
// tree, and %TEMP% is machine state a unit test must not pollute.
TEST(SmoothScrolling, IniRoundTrip) {
    wchar_t binaryDir[MAX_PATH]{};
    ASSERT_NE(GetModuleFileNameW(nullptr, binaryDir, MAX_PATH), 0u);
    *wcsrchr(binaryDir, L'\\') = L'\0'; // strip the exe name -> test binary dir
    const std::wstring configDir = std::wstring(binaryDir) + L"\\mdn_smooth_test_"
        + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(configDir.c_str(), nullptr);

    load(configDir);
    EXPECT_TRUE(current().smoothScrollingEnabled); // key absent -> default ON

    currentMutable().smoothScrollingEnabled = false;
    save();
    load(configDir);
    EXPECT_FALSE(current().smoothScrollingEnabled); // persisted OFF

    // Cleanup: the whole config dir belongs to this test only.
    DeleteFileW((configDir + L"\\MarkdownNative.ini").c_str());
    RemoveDirectoryW(configDir.c_str());
}

} // namespace mn::settings

