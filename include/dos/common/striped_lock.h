#pragma once

#include <array>
#include <mutex>
#include <string_view>

#include "dos/common/hash.h"

namespace dos {

// Serializes operations on the same key while letting different keys proceed in
// parallel, without keeping one mutex per object.
class StripedLock {
public:
    static constexpr size_t kStripes = 256;

    std::unique_lock<std::mutex> Lock(std::string_view key) {
        return std::unique_lock<std::mutex>(stripes_[Hash64(key) % kStripes]);
    }

private:
    std::array<std::mutex, kStripes> stripes_;
};

}  // namespace dos
