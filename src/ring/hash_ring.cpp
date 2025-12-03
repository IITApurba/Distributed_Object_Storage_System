#include "dos/ring/hash_ring.h"

#include <algorithm>
#include <mutex>

#include "dos/common/hash.h"

namespace dos {

HashRing::HashRing(int virtual_nodes) : virtual_nodes_(std::max(virtual_nodes, 1)) {}

void HashRing::AddNode(const std::string& node_id) {
    std::unique_lock lock(mutex_);
    if (!nodes_.insert(node_id).second) return;
    for (int i = 0; i < virtual_nodes_; ++i) {
        const uint64_t token = Hash64(node_id + "#" + std::to_string(i));
        // On the rare token collision the smaller id wins, so that every node
        // builds the same ring whatever order members were added in.
        auto [it, inserted] = tokens_.emplace(token, node_id);
        if (!inserted && node_id < it->second) it->second = node_id;
    }
}

void HashRing::RemoveNode(const std::string& node_id) {
    std::unique_lock lock(mutex_);
    if (nodes_.erase(node_id) == 0) return;
    for (auto it = tokens_.begin(); it != tokens_.end();) {
        it = it->second == node_id ? tokens_.erase(it) : std::next(it);
    }
}

std::vector<std::string> HashRing::PreferenceList(std::string_view key, size_t count) const {
    std::shared_lock lock(mutex_);
    std::vector<std::string> result;
    count = std::min(count, nodes_.size());
    if (count == 0) return result;

    result.reserve(count);
    auto it = tokens_.lower_bound(Hash64(key));
    for (size_t step = 0; step < tokens_.size() && result.size() < count; ++step, ++it) {
        if (it == tokens_.end()) it = tokens_.begin();
        if (std::find(result.begin(), result.end(), it->second) == result.end()) {
            result.push_back(it->second);
        }
    }
    return result;
}

size_t HashRing::NodeCount() const {
    std::shared_lock lock(mutex_);
    return nodes_.size();
}

}  // namespace dos
