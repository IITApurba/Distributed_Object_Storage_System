#include "dos/storage/record.h"

#include "dos/common/codec.h"
#include "dos/common/crc32c.h"

namespace dos {

ObjectRecord MakeRecord(std::string key, std::string data, uint64_t version,
                        std::string content_type) {
    ObjectRecord record;
    record.meta.key = std::move(key);
    record.meta.version = version;
    record.meta.size = data.size();
    record.meta.crc32c = Crc32c(data);
    record.meta.content_type = std::move(content_type);
    record.data = std::make_shared<const std::string>(std::move(data));
    return record;
}

ObjectRecord MakeTombstone(std::string key, uint64_t version) {
    ObjectRecord record = MakeRecord(std::move(key), "", version);
    record.meta.tombstone = true;
    return record;
}

Status VerifyRecord(const ObjectRecord& record) {
    const std::string_view data = record.bytes();
    if (data.size() != record.meta.size) {
        return Status::Corruption("size mismatch for '" + record.meta.key + "'");
    }
    if (Crc32c(data) != record.meta.crc32c) {
        return Status::Corruption("checksum mismatch for '" + record.meta.key + "'");
    }
    return Status::Ok();
}

std::string EncodeMeta(const ObjectMeta& meta) {
    std::string out;
    PutBytes(&out, meta.key);
    PutU64(&out, meta.version);
    PutU64(&out, meta.size);
    PutU32(&out, meta.crc32c);
    PutU8(&out, meta.tombstone ? 1 : 0);
    PutBytes(&out, meta.content_type);
    return out;
}

bool DecodeMeta(std::string_view input, ObjectMeta* meta) {
    Decoder decoder(input);
    std::string_view key;
    std::string_view content_type;
    uint8_t tombstone = 0;
    if (!decoder.GetBytes(&key) || !decoder.GetU64(&meta->version) ||
        !decoder.GetU64(&meta->size) || !decoder.GetU32(&meta->crc32c) ||
        !decoder.GetU8(&tombstone) || !decoder.GetBytes(&content_type)) {
        return false;
    }
    meta->key = key;
    meta->tombstone = tombstone != 0;
    meta->content_type = content_type;
    return decoder.empty();
}

}  // namespace dos
