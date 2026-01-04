#include <gtest/gtest.h>

#include <chrono>

#include "dos/cluster/membership.h"

namespace dos {
namespace {

using namespace std::chrono_literals;

TEST(Membership, DegradesWithSilenceAndRecoversOnHeartbeat) {
    auto now = std::chrono::steady_clock::time_point{};
    Membership membership("a", {{"a", "h:1"}, {"b", "h:2"}}, 2s, 6s, [&] { return now; });

    EXPECT_EQ(membership.StateOf("b"), MemberState::kAlive);
    now += 3s;
    EXPECT_EQ(membership.StateOf("b"), MemberState::kSuspect);
    EXPECT_TRUE(membership.IsReachable("b"));
    now += 4s;
    EXPECT_EQ(membership.StateOf("b"), MemberState::kDead);
    EXPECT_EQ(membership.StateOf("a"), MemberState::kAlive);  // never doubts itself
    membership.RecordHeartbeat("b");
    EXPECT_EQ(membership.StateOf("b"), MemberState::kAlive);
}

}  // namespace
}  // namespace dos
