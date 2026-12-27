// Unit tests for the Auto-show Preview policy (backlog P1.3).
#include <gtest/gtest.h>

#include "settings/settings_store.h"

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

} // namespace mn::settings
