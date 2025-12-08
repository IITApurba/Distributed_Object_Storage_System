#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "dos/common/status.h"

namespace dos {

struct ObjectMeta {
    std::string key;
    uint64_t version = 0;
    uint64_t size = 0;
    uint32_t crc32c = 0;
    bool tombstone = false;
    std::string content_type;
};

// An object plus its payload. The payload is shared and immutable so that
// fanning a write out to several replicas never copies it.
struct ObjectRecord {
    ObjectMeta meta;
    std::shared_ptr<const std::string> data;

    std::string_view bytes() const { return data ? std::string_view(*data) : std::string_view(); }
};

// Builds a record and fills in size and checksum.
ObjectRecord MakeRecord(std::string key, std::string data, uint64_t version,
                        std::string content_type = "");
ObjectRecord MakeTombstone(std::string key, uint64_t version);

// Checks the payload against the size and checksum in the metadata.
Status VerifyRecord(const ObjectRecord& record);

std::string EncodeMeta(const ObjectMeta& meta);
bool DecodeMeta(std::string_view input, ObjectMeta* meta);

}  // namespace dos
