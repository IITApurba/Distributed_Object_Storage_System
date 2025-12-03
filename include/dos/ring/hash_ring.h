#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

namespace dos {

// Consistent hash ring with virtual nodes. Adding or removing a node only moves
// the keys adjacent to that node's tokens.
class HashRing {
public:
    explicit HashRing(int virtual_nodes = 128);

    void AddNode(const std::string& node_id);
    void RemoveNode(const std::string& node_id);

    // The first `count` distinct nodes clockwise from the key's position.
    std::vector<std::string> PreferenceList(std::string_view key, size_t count) const;

    size_t NodeCount() const;

private:
    const int virtual_nodes_;
    mutable std::shared_mutex mutex_;
    std::map<uint64_t, std::string> tokens_;
    std::set<std::string> nodes_;
};

}  // namespace dos
