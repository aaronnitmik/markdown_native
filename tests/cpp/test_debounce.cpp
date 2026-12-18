// Unit tests for the debounce helper (virtual clock).
#include <gtest/gtest.h>

#include <vector>

#include "utils/debounce.h"

namespace mn::utils {
namespace {

struct FakeClock {
    int64_t now = 0;
    int64_t operator()() const { return now; }
};

} // namespace

TEST(Debounce, FiresAfterQuietPeriod) {
    FakeClock clock;
    int fired = 0;
    Debounce d(10, [&] { ++fired; }, [&] { return clock.now; });
    d.call();
    clock.now = 9;
    d.tick();
    EXPECT_EQ(fired, 0);
    clock.now = 10;
    d.tick();
    EXPECT_EQ(fired, 1);
}

TEST(Debounce, CoalescesRapidCalls) {
    FakeClock clock;
    int fired = 0;
    Debounce d(10, [&] { ++fired; }, [&] { return clock.now; });
    d.call();
    clock.now = 5;
    d.call(); // pushes the deadline to 15
    clock.now = 10;
    d.tick();
    EXPECT_EQ(fired, 0);
    clock.now = 15;
    d.tick();
    EXPECT_EQ(fired, 1);
}

TEST(Debounce, FlushFiresImmediately) {
    FakeClock clock;
    int fired = 0;
    Debounce d(100, [&] { ++fired; }, [&] { return clock.now; });
    d.call();
    d.flush();
    EXPECT_EQ(fired, 1);
    EXPECT_FALSE(d.pending());
}

TEST(Debounce, NoPendingNoFire) {
    FakeClock clock;
    int fired = 0;
    Debounce d(10, [&] { ++fired; }, [&] { return clock.now; });
    d.tick();
    EXPECT_EQ(fired, 0);
}

} // namespace mn::utils
