#include "dos/common/crc32c.h"

#include <array>
#include <cstring>

#if defined(__ARM_FEATURE_CRC32)
#include <arm_acle.h>
#elif defined(__x86_64__)
#include <nmmintrin.h>
#endif

namespace dos {
namespace {

constexpr uint32_t kPolynomial = 0x82f63b78u;

std::array<uint32_t, 256> BuildTable() {
    std::array<uint32_t, 256> table{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t crc = i;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1) ? (crc >> 1) ^ kPolynomial : crc >> 1;
        }
        table[i] = crc;
    }
    return table;
}

#if defined(__ARM_FEATURE_CRC32)
uint32_t Crc32cHardware(const uint8_t* p, size_t n, uint32_t crc) {
    while (n >= 8) {
        uint64_t word;
        std::memcpy(&word, p, sizeof(word));
        crc = __crc32cd(crc, word);
        p += 8;
        n -= 8;
    }
    while (n-- > 0) crc = __crc32cb(crc, *p++);
    return crc;
}
#elif defined(__x86_64__)
__attribute__((target("sse4.2"))) uint32_t Crc32cHardware(const uint8_t* p, size_t n,
                                                          uint32_t crc) {
    uint64_t wide = crc;
    while (n >= 8) {
        uint64_t word;
        std::memcpy(&word, p, sizeof(word));
        wide = _mm_crc32_u64(wide, word);
        p += 8;
        n -= 8;
    }
    crc = static_cast<uint32_t>(wide);
    while (n-- > 0) crc = _mm_crc32_u8(crc, *p++);
    return crc;
}
#endif

}  // namespace

namespace internal {

uint32_t Crc32cPortable(const void* data, size_t length, uint32_t seed) {
    static const std::array<uint32_t, 256> table = BuildTable();
    const auto* p = static_cast<const uint8_t*>(data);
    uint32_t crc = ~seed;
    for (size_t i = 0; i < length; ++i) {
        crc = table[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
    }
    return ~crc;
}

}  // namespace internal

uint32_t Crc32c(const void* data, size_t length, uint32_t seed) {
#if defined(__ARM_FEATURE_CRC32)
    return ~Crc32cHardware(static_cast<const uint8_t*>(data), length, ~seed);
#elif defined(__x86_64__)
    static const bool has_sse42 = __builtin_cpu_supports("sse4.2");
    if (has_sse42) {
        return ~Crc32cHardware(static_cast<const uint8_t*>(data), length, ~seed);
    }
    return internal::Crc32cPortable(data, length, seed);
#else
    return internal::Crc32cPortable(data, length, seed);
#endif
}

}  // namespace dos
