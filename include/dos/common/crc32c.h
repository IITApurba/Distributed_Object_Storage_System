#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace dos {

// CRC32C (Castagnoli). Uses the CPU's CRC instructions when available and a
// table-driven implementation otherwise. Pass a previous result as `seed` to
// checksum data incrementally.
uint32_t Crc32c(const void* data, size_t length, uint32_t seed = 0);

inline uint32_t Crc32c(std::string_view data, uint32_t seed = 0) {
    return Crc32c(data.data(), data.size(), seed);
}

namespace internal {
uint32_t Crc32cPortable(const void* data, size_t length, uint32_t seed);
}

}  // namespace dos
