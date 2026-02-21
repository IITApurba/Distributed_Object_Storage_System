// End-to-end tests: real nodes talking gRPC over loopback.
#include <gtest/gtest.h>
#include <unistd.h>

#include <memory>
#include <string>
#include <vector>

#include "dos/client/client.h"
#include "dos/server/node.h"
#include "test_util.h"

namespace dos {
namespace {

using namespace std::chrono_literals;

class ClusterTest : public ::testing::Test {
protected:
    static constexpr int kNodes = 3;

    void SetUp() override {
        const int base = 20000 + static_cast<int>(getpid() % 20000);
        for (int i = 0; i < kNodes; ++i) {
            const std::string address = "127.0.0.1:" + std::to_string(base + i);
            addresses_.push_back(address);
            peers_.push_back({"node" + std::to_string(i), address});
        }
        nodes_.resize(kNodes);
        for (int i = 0; i < kNodes; ++i) StartNode(i);
    }

    void StartNode(int i) {
        NodeConfig config;
        config.node_id = peers_[i].id;
        config.listen_address = addresses_[i];
        config.data_dir = dirs_[i].path();
        config.peers = peers_;
        config.chunk_bytes = 1024;  // force multi-chunk streams
        config.heartbeat_interval = 100ms;
        config.suspect_after = 500ms;
        config.dead_after = 1000ms;
        config.hint_interval = 200ms;
        config.anti_entropy_interval = 500ms;
        auto node = Node::Start(config);
        ASSERT_TRUE(node.ok()) << node.status().ToString();
        nodes_[i] = std::move(node.value());
    }

    testing::TempDir dirs_[kNodes];
    std::vector<std::string> addresses_;
    std::vector<PeerConfig> peers_;
    std::vector<std::unique_ptr<Node>> nodes_;
};

TEST_F(ClusterTest, ReadsFromAnyNodeWhatWasWrittenToAnother) {
    const std::string data(10000, 'x');
    ASSERT_TRUE(Client({addresses_[0]}).Put("big", data).ok());
    for (const auto& address : addresses_) {
        const auto read = Client({address}).Get("big");
        ASSERT_TRUE(read.ok()) << read.status().ToString();
        EXPECT_EQ(read.value(), data);
    }
    ASSERT_TRUE(Client({addresses_[1]}).Delete("big").ok());
    EXPECT_EQ(Client({addresses_[2]}).Get("big").status().code(), Code::kNotFound);
}

TEST_F(ClusterTest, StaysAvailableThroughANodeFailureAndCatchesItUp) {
    nodes_[2].reset();

    Client client({addresses_[2], addresses_[0]});  // fails over from the dead node
    const auto put = client.Put("k", "written while node2 was down");
    ASSERT_TRUE(put.ok()) << put.status().ToString();
    EXPECT_EQ(client.Get("k").value(), "written while node2 was down");

    StartNode(2);
    EXPECT_TRUE(testing::Eventually([&] { return nodes_[2]->engine().Get("k").ok(); }));
}

TEST_F(ClusterTest, HandlesConcurrentClients) {
    std::vector<std::thread> clients;
    for (int t = 0; t < 8; ++t) {
        clients.emplace_back([&, t] {
            Client client({addresses_[t % kNodes]});
            for (int i = 0; i < 10; ++i) {
                const std::string key = "k-" + std::to_string(t) + "-" + std::to_string(i);
                EXPECT_TRUE(client.Put(key, key).ok());
                const auto read = client.Get(key);
                EXPECT_TRUE(read.ok() && read.value() == key);
            }
        });
    }
    for (auto& client : clients) client.join();
}

}  // namespace
}  // namespace dos
