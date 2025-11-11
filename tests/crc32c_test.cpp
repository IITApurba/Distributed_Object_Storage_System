#include <gtest/gtest.h>

#include <string>

#include "dos/common/crc32c.h"

namespace dos {
namespace {

TEST(Crc32c, MatchesKnownVector) { EXPECT_EQ(Crc32c("123456789"), 0xe3069283u); }

TEST(Crc32c, HardwareAndPortableAgree) {
    std::string data;
    for (int i = 0; i < 4099; ++i) data.push_back(static_cast<char>(i * 31));
    for (const size_t length : {0u, 1u, 7u, 8u, 9u, 63u, 4099u}) {
        EXPECT_EQ(Crc32c(data.data(), length), internal::Crc32cPortable(data.data(), length, 0));
    }
}

TEST(Crc32c, CanBeComputedIncrementally) {
    const std::string data = "the quick brown fox jumps over the lazy dog";
    EXPECT_EQ(Crc32c(data.substr(10), Crc32c(data.substr(0, 10))), Crc32c(data));
}

}  // namespace
}  // namespace dos
