#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace dos {

// Little-endian, length-prefixed binary encoding for on-disk records.
void PutU8(std::string* out, uint8_t value);
void PutU32(std::string* out, uint32_t value);
void PutU64(std::string* out, uint64_t value);
void PutBytes(std::string* out, std::string_view value);

// Sequential decoder. Every getter returns false, without advancing past the
// end, when the input is truncated.
class Decoder {
public:
    explicit Decoder(std::string_view input) : input_(input) {}

    bool GetU8(uint8_t* value);
    bool GetU32(uint32_t* value);
    bool GetU64(uint64_t* value);
    bool GetBytes(std::string_view* value);
    bool empty() const { return input_.empty(); }

private:
    std::string_view input_;
};

}  // namespace dos
