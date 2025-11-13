#include "dos/common/hash.h"

namespace dos {

uint64_t Mix64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
}

uint64_t Hash64(std::string_view data) {
    uint64_t hash = 0xcbf29ce484222325ULL;  // FNV-1a
    for (const unsigned char c : data) {
        hash ^= c;
        hash *= 0x100000001b3ULL;
    }
    return Mix64(hash);
}

}  // namespace dos
