#include "dos/common/codec.h"

namespace dos {
namespace {

template <typename T>
void PutFixed(std::string* out, T value) {
    for (size_t i = 0; i < sizeof(T); ++i) {
        out->push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    }
}

template <typename T>
bool GetFixed(std::string_view* in, T* value) {
    if (in->size() < sizeof(T)) return false;
    T result = 0;
    for (size_t i = 0; i < sizeof(T); ++i) {
        result |= static_cast<T>(static_cast<unsigned char>((*in)[i])) << (8 * i);
    }
    in->remove_prefix(sizeof(T));
    *value = result;
    return true;
}

}  // namespace

void PutU8(std::string* out, uint8_t value) { out->push_back(static_cast<char>(value)); }
void PutU32(std::string* out, uint32_t value) { PutFixed(out, value); }
void PutU64(std::string* out, uint64_t value) { PutFixed(out, value); }

void PutBytes(std::string* out, std::string_view value) {
    PutU32(out, static_cast<uint32_t>(value.size()));
    out->append(value);
}

bool Decoder::GetU8(uint8_t* value) { return GetFixed(&input_, value); }
bool Decoder::GetU32(uint32_t* value) { return GetFixed(&input_, value); }
bool Decoder::GetU64(uint64_t* value) { return GetFixed(&input_, value); }

bool Decoder::GetBytes(std::string_view* value) {
    uint32_t length = 0;
    if (!GetU32(&length) || input_.size() < length) return false;
    *value = input_.substr(0, length);
    input_.remove_prefix(length);
    return true;
}

}  // namespace dos
