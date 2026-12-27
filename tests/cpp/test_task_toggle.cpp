// Unit tests for the taskToggle protocol frame (M4, AGENTS.md §5.6):
//  - mn::render::parseTaskToggleMessage — the JS->C++ taskToggle message.
//    The frame is {"type":"taskToggle","v":1,"offset":<uint64>,"checked":<bool>}.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "render/task_toggle.h"

namespace mn {

TEST(TaskToggleParse, ValidFrames) {
    std::uint64_t offset = 0;
    bool checked = false;
    ASSERT_TRUE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":123,\"checked\":true}", offset, checked));
    EXPECT_EQ(offset, 123u);
    EXPECT_TRUE(checked);

    ASSERT_TRUE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":0,\"checked\":false}", offset, checked));
    EXPECT_EQ(offset, 0u);
    EXPECT_FALSE(checked);
}

TEST(TaskToggleParse, AcceptsWhitespaceAndUnknownKeys) {
    std::uint64_t offset = 0;
    bool checked = false;
    ASSERT_TRUE(render::parseTaskToggleMessage(
        "  { \"v\" : 1 , \"extra\" : { \"a\" : [ 1 , null ] } , \"offset\" : 77 , "
        "\"checked\" : false , \"type\" : \"taskToggle\" }  ",
        offset, checked));
    EXPECT_EQ(offset, 77u);
    EXPECT_FALSE(checked);
}

TEST(TaskToggleParse, MaxUint64) {
    std::uint64_t offset = 0;
    bool checked = false;
    ASSERT_TRUE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":18446744073709551615,\"checked\":false}",
        offset, checked));
    EXPECT_EQ(offset, 18446744073709551615ull);
}

TEST(TaskToggleParse, RejectsMalformedFrames) {
    std::uint64_t offset = 0;
    bool checked = false;
    // Wrong message type.
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"sectionsChanged\",\"v\":1,\"offset\":1,\"checked\":true}", offset, checked));
    // Wrong protocol version.
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":2,\"offset\":1,\"checked\":true}", offset, checked));
    // Missing fields.
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"checked\":true}", offset, checked));
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":1}", offset, checked));
    // Wrong types.
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":\"1\",\"checked\":true}", offset, checked));
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":1,\"checked\":\"yes\"}", offset, checked));
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":1,\"checked\":1}", offset, checked));
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":-1,\"checked\":true}", offset, checked));
    // Offset overflow (UINT64_MAX + 1 in decimal).
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":18446744073709551616,\"checked\":false}",
        offset, checked));
    // Not JSON / empty / not an object / trailing garbage.
    EXPECT_FALSE(render::parseTaskToggleMessage("not json", offset, checked));
    EXPECT_FALSE(render::parseTaskToggleMessage("", offset, checked));
    EXPECT_FALSE(render::parseTaskToggleMessage("[]", offset, checked));
    EXPECT_FALSE(render::parseTaskToggleMessage("{}", offset, checked));
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":1,\"checked\":true} extra", offset, checked));
    // Unterminated string.
    EXPECT_FALSE(render::parseTaskToggleMessage(
        "{\"type\":\"taskToggle\",\"v\":1,\"offset\":1,\"checked\":tru", offset, checked));
}

} // namespace mn
