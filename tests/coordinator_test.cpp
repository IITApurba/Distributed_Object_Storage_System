#include <gtest/gtest.h>

#include <chrono>

#include "dos/replication/coordinator.h"
#include "dos/replication/hinted_handoff.h"
#include "fake_transport.h"
#include "test_util.h"

namespace dos {
namespace {

using namespace std::chrono_literals;

class CoordinatorTest : public ::testing::Test {
protected:
    CoordinatorTest() {
        for (const char* node : {"a", "b", "c"}) ring_.AddNode(node);
    }

    testing::FakeTransport transport_{"a", "b", "c"};
    HashRing ring_;
    Membership membership_{"a", {{"a", ""}, {"b", ""}, {"c", ""}}, 1h, 2h};
    ThreadPool pool_{2};
    HybridClock clock_;
    Coordinator coordinator_{
        {&ring_, &membership_, &transport_, &transport_.engine("a"), &pool_, &clock_},
        ReplicationConfig{3, 2, 2},
        2s};
};

TEST_F(CoordinatorTest, WritesEveryReplica) {
    ASSERT_TRUE(coordinator_.Put("k", "v", "").ok());
    for (const char* node : {"a", "b", "c"}) EXPECT_TRUE(transport_.engine(node).Get("k").ok());
}

TEST_F(CoordinatorTest, SurvivesOneFailedReplicaAndHandsOffLater) {
    transport_.SetDown("c", true);
    ASSERT_TRUE(coordinator_.Put("k", "v", "").ok());
    EXPECT_EQ(coordinator_.Get("k").value().bytes(), "v");
    ASSERT_TRUE(testing::Eventually([&] { return transport_.engine("a").HintCount() == 1; }));

    transport_.SetDown("c", false);
    HintedHandoff handoff(&transport_.engine("a"), &membership_, &transport_);
    EXPECT_EQ(handoff.RunOnce(), 1u);
    EXPECT_EQ(transport_.engine("c").Get("k").value().bytes(), "v");
    EXPECT_EQ(transport_.engine("a").HintCount(), 0u);
}

TEST_F(CoordinatorTest, FailsWhenTheQuorumIsLost) {
    transport_.SetDown("b", true);
    transport_.SetDown("c", true);
    EXPECT_EQ(coordinator_.Put("k", "v", "").status().code(), Code::kUnavailable);
    EXPECT_EQ(coordinator_.Get("k").status().code(), Code::kUnavailable);
    EXPECT_TRUE(coordinator_.Put("k2", "v", "", Consistency::kOne).ok());
}

TEST_F(CoordinatorTest, ReadRepairsAStaleReplica) {
    ASSERT_TRUE(coordinator_.Put("k", "old", "").ok());
    transport_.SetDown("c", true);
    ASSERT_TRUE(coordinator_.Put("k", "new", "").ok());
    transport_.SetDown("c", false);

    EXPECT_EQ(coordinator_.Get("k", Consistency::kAll).value().bytes(), "new");
    coordinator_.WaitForRepairs();
    EXPECT_EQ(transport_.engine("c").Get("k").value().bytes(), "new");
}

TEST_F(CoordinatorTest, ServesAnIntactCopyWhenOneIsCorrupt) {
    ASSERT_TRUE(coordinator_.Put("k", "v", "").ok());
    transport_.Corrupt("a");
    EXPECT_EQ(coordinator_.Get("k").value().bytes(), "v");
}

TEST_F(CoordinatorTest, DeleteHidesTheObject) {
    ASSERT_TRUE(coordinator_.Put("k", "v", "").ok());
    ASSERT_TRUE(coordinator_.Delete("k").ok());
    EXPECT_EQ(coordinator_.Get("k").status().code(), Code::kNotFound);
    EXPECT_EQ(coordinator_.Head("k").status().code(), Code::kNotFound);
}

}  // namespace
}  // namespace dos
