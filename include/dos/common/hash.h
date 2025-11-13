#pragma once

#include <cstdint>
#include <string_view>

namespace dos {

// Stable 64-bit hash used for ring placement, lock striping and digests. It must
// give the same result on every node, so std::hash is not suitable.
uint64_t Hash64(std::string_view data);

// Avalanche step (splitmix64 finalizer).
uint64_t Mix64(uint64_t value);

}  // namespace dos
