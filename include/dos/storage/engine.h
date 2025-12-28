#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

#include "dos/common/status.h"
#include "dos/common/striped_lock.h"
#include "dos/storage/record.h"
#include "dos/storage/wal.h"

namespace rocksdb {
class ColumnFamilyHandle;
class DB;
class WriteBatch;
}  // namespace rocksdb

namespace dos {

struct EngineOptions {
    std::string data_dir;
    bool sync_wal = true;
    size_t checkpoint_bytes = 64 * 1024 * 1024;
};

// A write that is waiting for an unreachable replica.
struct Hint {
    std::string target;
    ObjectRecord record;
};

// Local storage for one node: RocksDB holds the data and our write-ahead log
// makes each change durable first. RocksDB's own log is disabled so bytes are
// journaled only once.
class StorageEngine {
public:
    static Result<std::unique_ptr<StorageEngine>> Open(const EngineOptions& options);
    ~StorageEngine();

    StorageEngine(const StorageEngine&) = delete;
    StorageEngine& operator=(const StorageEngine&) = delete;

    // Stores the record unless an equal or newer intact version already exists,
    // in which case it succeeds without changing anything.
    Status Put(const ObjectRecord& record);

    // Returns the record, including tombstones, after verifying its checksum.
    Result<ObjectRecord> Get(std::string_view key) const;
    Result<ObjectMeta> Head(std::string_view key) const;

    // Metadata in key order, starting after `after`.
    std::vector<ObjectMeta> Scan(std::string_view after, size_t limit) const;

    // Physically removes tombstones older than the given wall clock time.
    size_t PurgeTombstones(uint64_t older_than_millis);

    Status PutHint(const std::string& target, const ObjectRecord& record);
    std::vector<Hint> HintsFor(const std::string& target, size_t limit) const;
    // Removes the hint only if it still holds the delivered version.
    Status RemoveHint(const std::string& target, const std::string& key, uint64_t version);
    size_t HintCount() const;

    // Flushes RocksDB and empties the log.
    Status Checkpoint();

private:
    StorageEngine() = default;

    Status Recover();
    Status Commit(const std::string& log_entry);
    Status Apply(std::string_view log_entry);
    void MaybeCheckpoint();

    EngineOptions options_;
    std::unique_ptr<rocksdb::DB> db_;
    rocksdb::ColumnFamilyHandle* default_cf_ = nullptr;
    rocksdb::ColumnFamilyHandle* meta_cf_ = nullptr;
    rocksdb::ColumnFamilyHandle* data_cf_ = nullptr;
    rocksdb::ColumnFamilyHandle* hint_cf_ = nullptr;
    std::unique_ptr<WriteAheadLog> wal_;

    StripedLock locks_;
    // Writers hold this shared; a checkpoint holds it exclusively.
    mutable std::shared_mutex checkpoint_mutex_;
};

}  // namespace dos
