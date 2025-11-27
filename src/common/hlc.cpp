#include "dos/common/hlc.h"

#include <algorithm>
#include <chrono>

namespace dos {

uint64_t HybridClock::WallMillis() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::system_clock::now().time_since_epoch())
                                     .count());
}

uint64_t HybridClock::Now() {
    std::lock_guard<std::mutex> lock(mutex_);
    last_ = std::max(last_ + 1, WallMillis() << 16);
    return last_;
}

void HybridClock::Observe(uint64_t version) {
    std::lock_guard<std::mutex> lock(mutex_);
    last_ = std::max(last_, version);
}

}  // namespace dos
