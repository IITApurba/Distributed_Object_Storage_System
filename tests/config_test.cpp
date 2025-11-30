#include <gtest/gtest.h>

#include "dos/common/config.h"

namespace dos {
namespace {

TEST(Config, ParsesFlags) {
    const char* argv[] = {"dos-node", "--node-id=a", "--peers=a=h1:1,b=h2:2,c=h3:3",
                          "--write-quorum=3", "--read-quorum=1"};
    const auto config = ParseNodeConfig(5, argv);
    ASSERT_TRUE(config.ok()) << config.status().ToString();
    EXPECT_EQ(config.value().peers.size(), 3u);
    EXPECT_EQ(config.value().replication.write_quorum, 3);
    EXPECT_EQ(config.value().replication.read_quorum, 1);
}

TEST(Config, RejectsQuorumLargerThanReplicaCount) {
    const char* argv[] = {"dos-node", "--node-id=a", "--peers=a=h:1,b=h:2,c=h:3",
                          "--write-quorum=4"};
    EXPECT_FALSE(ParseNodeConfig(4, argv).ok());
}

TEST(Config, RejectsBadPeerList) {
    EXPECT_FALSE(ParsePeers("a").ok());
    EXPECT_FALSE(ParsePeers("a=h:1,a=h:2").ok());
}

}  // namespace
}  // namespace dos
