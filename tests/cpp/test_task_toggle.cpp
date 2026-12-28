// Unit tests for the taskToggle protocol frame (M4, AGENTS.md §5.6):
//  - mn::render::parseTaskToggleMessage — the JS->C++ taskToggle message.
//    The frame is {"type":"taskToggle","v":1,"offset":<uint64>,"checked":<bool>}.
//  - mn::render::isValidTaskMarkerRange / isTaskMarkerTriple /
//    taskToggleShouldApply — the pure marker validation and the no-op
//    decision table (audit 2026-12-28: overflow + three-byte grammar).
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "render/task_toggle.h"
#include "render/task_toggle_command.h"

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

// Audit 2026-12-28 (both models): the bounds check must not do arithmetic on
// `offset` — `offset + 2` wraps for offset near UINT64_MAX and used to pass.
TEST(TaskToggleBounds, OverflowProofRangeCheck) {
    constexpr std::uint64_t kMax = 18446744073709551615ull; // UINT64_MAX
    // Any offset at/above UINT64_MAX-1 must be rejected for every length:
    // the old `offset + 2 >= length` wrapped `UINT64_MAX-1 + 2` to 0.
    EXPECT_FALSE(render::isValidTaskMarkerRange(kMax, 100));
    EXPECT_FALSE(render::isValidTaskMarkerRange(kMax - 1, 100));
    EXPECT_FALSE(render::isValidTaskMarkerRange(kMax - 2, 100));
    // Offset beyond the document.
    EXPECT_FALSE(render::isValidTaskMarkerRange(101, 100));
    EXPECT_FALSE(render::isValidTaskMarkerRange(100, 100));
    // Not enough room for "[ ]" (3 bytes).
    EXPECT_FALSE(render::isValidTaskMarkerRange(98, 100)); // only 2 bytes left
    // Valid: exactly 3 bytes to the end.
    EXPECT_TRUE(render::isValidTaskMarkerRange(97, 100));
    // Empty/tiny documents.
    EXPECT_FALSE(render::isValidTaskMarkerRange(0, 0));
    EXPECT_FALSE(render::isValidTaskMarkerRange(0, 2));
    EXPECT_TRUE(render::isValidTaskMarkerRange(0, 3));
    // Large 64-bit length stays safe.
    EXPECT_TRUE(render::isValidTaskMarkerRange(kMax - 3, kMax));
    EXPECT_FALSE(render::isValidTaskMarkerRange(kMax - 2, kMax));
    // Offset == documentLength at the maximum (zero room, offset <= length
    // alone is not enough — the three-byte room check must still reject).
    EXPECT_FALSE(render::isValidTaskMarkerRange(kMax, kMax));
}

// Audit 2026-12-28: checking only the state byte let prose like "a x b"
// pass; all three bytes must match the marker grammar.
TEST(TaskToggleBounds, TripleByteGrammar) {
    EXPECT_TRUE(render::isTaskMarkerTriple('[', ' ', ']'));
    EXPECT_TRUE(render::isTaskMarkerTriple('[', 'x', ']'));
    EXPECT_TRUE(render::isTaskMarkerTriple('[', 'X', ']'));
    // Wrong brackets.
    EXPECT_FALSE(render::isTaskMarkerTriple('a', ' ', ']'));
    EXPECT_FALSE(render::isTaskMarkerTriple('[', ' ', 'b'));
    EXPECT_FALSE(render::isTaskMarkerTriple('(', 'x', ')'));
    // Prose that used to pass the offset+1-only check ("a x b" → ' ' at +1).
    EXPECT_FALSE(render::isTaskMarkerTriple('a', ' ', 'b'));
    EXPECT_FALSE(render::isTaskMarkerTriple(' ', 'x', ' '));
    // Invalid state byte.
    EXPECT_FALSE(render::isTaskMarkerTriple('[', 'y', ']'));
    EXPECT_FALSE(render::isTaskMarkerTriple('[', '\0', ']'));
}

// Review follow-up (audit 2026-12-28): "already in target state" must be a
// no-op, decided by the item STATE (done/not done), not the byte ('x' vs
// 'X'). "[X]" + checked=true is a no-op even though the byte would change.
TEST(TaskToggleApply, ShouldApplyDecisionTable) {
    // Apply: unchecked -> checked and checked -> unchecked.
    EXPECT_TRUE(render::taskToggleShouldApply('[', ' ', ']', true));
    EXPECT_TRUE(render::taskToggleShouldApply('[', 'x', ']', false));
    EXPECT_TRUE(render::taskToggleShouldApply('[', 'X', ']', false));
    // No-op: already in the requested state (state comparison, not byte).
    EXPECT_FALSE(render::taskToggleShouldApply('[', 'x', ']', true));
    EXPECT_FALSE(render::taskToggleShouldApply('[', 'X', ']', true));
    EXPECT_FALSE(render::taskToggleShouldApply('[', ' ', ']', false));
    // Not a marker at all — never applies.
    EXPECT_FALSE(render::taskToggleShouldApply('a', ' ', 'b', true));
    EXPECT_FALSE(render::taskToggleShouldApply(' ', 'x', ' ', false));
    // Non-ASCII bytes in the triple (mid-UTF-8 continuation / lead bytes
    // can never form the ASCII marker grammar).
    EXPECT_FALSE(render::taskToggleShouldApply('\x80', ' ', ']', true));
    EXPECT_FALSE(render::taskToggleShouldApply('[', '\xC0', ']', false));
}

} // namespace mn
