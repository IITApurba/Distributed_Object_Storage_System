#include <gtest/gtest.h>

#include <map>
#include <set>
#include <string>

#include "dos/ring/hash_ring.h"

namespace dos {
namespace {

HashRing* Fill(HashRing* ring, std::initializer_list<const char*> nodes) {
    for (const char* node : nodes) ring->AddNode(node);
    return ring;
}

TEST(HashRing, PreferenceListHoldsDistinctNodes) {
    HashRing ring;
    Fill(&ring, {"a", "b", "c", "d"});
    const auto nodes = ring.PreferenceList("some-key", 3);
    EXPECT_EQ(std::set<std::string>(nodes.begin(), nodes.end()).size(), 3u);
}

TEST(HashRing, CannotReturnMoreNodesThanExist) {
    HashRing ring;
    EXPECT_TRUE(ring.PreferenceList("k", 3).empty());
    ring.AddNode("a");
    EXPECT_EQ(ring.PreferenceList("k", 3).size(), 1u);
}

TEST(HashRing, PlacementIgnoresInsertionOrder) {
    HashRing first;
    HashRing second;
    Fill(&first, {"a", "b", "c"});
    Fill(&second, {"c", "a", "b"});
    for (int i = 0; i < 200; ++i) {
        const std::string key = "key-" + std::to_string(i);
        EXPECT_EQ(first.PreferenceList(key, 2), second.PreferenceList(key, 2));
    }
}

TEST(HashRing, RemovingANodeOnlyMovesItsKeys) {
    HashRing ring;
    Fill(&ring, {"a", "b", "c", "d"});
    std::map<std::string, std::string> before;
    for (int i = 0; i < 500; ++i) {
        const std::string key = "key-" + std::to_string(i);
        before[key] = ring.PreferenceList(key, 1).front();
    }
    ring.RemoveNode("d");
    for (const auto& [key, owner] : before) {
        if (owner != "d") EXPECT_EQ(ring.PreferenceList(key, 1).front(), owner);
    }
}

}  // namespace
}  // namespace dos
