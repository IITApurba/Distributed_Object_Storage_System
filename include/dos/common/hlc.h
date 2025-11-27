#pragma once

#include <cstdint>
#include <mutex>

namespace dos {

// Hybrid logical clock used to version objects. The upper 48 bits hold wall
// clock milliseconds and the lower 16 bits a logical counter, so versions are
// monotonic on a node and stay close to real time across nodes.
class HybridClock {
public:
    uint64_t Now();

    // Advances past a version seen from another node.
    void Observe(uint64_t version);

    static uint64_t PhysicalMillis(uint64_t version) { return version >> 16; }
    static uint64_t WallMillis();

private:
    std::mutex mutex_;
    uint64_t last_ = 0;
};

}  // namespace dos
