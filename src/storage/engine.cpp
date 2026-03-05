#include "dos/storage/engine.h"

#include <rocksdb/cache.h>
#include <rocksdb/db.h>
#include <rocksdb/filter_policy.h>
#include <rocksdb/table.h>
#include <rocksdb/write_batch.h>

#include <filesystem>
#include <mutex>

#include "dos/common/codec.h"
#include "dos/common/hlc.h"
#include "dos/common/logging.h"

namespace dos {
namespace {

enum class Op : uint8_t { kPutObject = 1, kPutHint = 2, kRemoveHint = 3, kPurge = 4 };

Status FromRocks(const rocksdb::Status& status) {
    if (status.ok()) return Status::Ok();
    if (status.IsNotFound()) return Status::NotFound("key not found");
    if (status.IsCorruption()) return Status::Corruption(status.ToString());
    return Status::IOError(status.ToString());
}

rocksdb::Slice ToSlice(std::string_view view) { return {view.data(), view.size()}; }

std::string HintKey(std::string_view target, std::string_view key) {
    std::string out(target);
    out.push_back('\0');
    out.append(key);
    return out;
}

std::string EncodePut(Op op, std::string_view target, const ObjectRecord& record) {
    std::string entry;
    PutU8(&entry, static_cast<uint8_t>(op));
    PutBytes(&entry, target);
    PutBytes(&entry, EncodeMeta(record.meta));
    PutBytes(&entry, record.bytes());
    return entry;
}

// RocksDB changed DB::Open's out-parameter from DB** to std::unique_ptr<DB>*.
// This accepts either, so both distribution packages and new releases build.
template <typename Db>
rocksdb::Status OpenDb(const rocksdb::DBOptions& options, const std::string& path,
                       const std::vector<rocksdb::ColumnFamilyDescriptor>& families,
                       std::vector<rocksdb::ColumnFamilyHandle*>* handles,
                       std::unique_ptr<Db>* db) {
    if constexpr (requires { Db::Open(options, path, families, handles, db); }) {
        return Db::Open(options, path, families, handles, db);
    } else {
        Db* raw = nullptr;
        const auto status = Db::Open(options, path, families, handles, &raw);
        db->reset(raw);
        return status;
    }
}

}  // namespace

Result<std::unique_ptr<StorageEngine>> StorageEngine::Open(const EngineOptions& options) {
    std::error_code ec;
    std::filesystem::create_directories(options.data_dir, ec);
    if (ec) return Status::IOError("create " + options.data_dir + ": " + ec.message());

    std::unique_ptr<StorageEngine> engine(new StorageEngine());
    engine->options_ = options;

    rocksdb::DBOptions db_options;
    db_options.create_if_missing = true;
    db_options.create_missing_column_families = true;
    // Without RocksDB's log, column families must flush together to stay consistent.
    db_options.atomic_flush = true;
    db_options.IncreaseParallelism(4);

    rocksdb::BlockBasedTableOptions table;
    table.block_cache = rocksdb::NewLRUCache(128 * 1024 * 1024);
    table.filter_policy.reset(rocksdb::NewBloomFilterPolicy(10));

    rocksdb::ColumnFamilyOptions small;
    small.table_factory.reset(rocksdb::NewBlockBasedTableFactory(table));

    // Large values go to blob files so compaction does not keep rewriting them.
    rocksdb::ColumnFamilyOptions large = small;
    large.enable_blob_files = true;
    large.min_blob_size = 16 * 1024;
    large.enable_blob_garbage_collection = true;

    const std::vector<rocksdb::ColumnFamilyDescriptor> families = {
        {rocksdb::kDefaultColumnFamilyName, small},
        {"meta", small},
        {"data", large},
        {"hints", large},
    };
    std::vector<rocksdb::ColumnFamilyHandle*> handles;
    const auto opened =
        OpenDb(db_options, options.data_dir + "/rocksdb", families, &handles, &engine->db_);
    if (!opened.ok()) return FromRocks(opened);
    engine->default_cf_ = handles[0];
    engine->meta_cf_ = handles[1];
    engine->data_cf_ = handles[2];
    engine->hint_cf_ = handles[3];

    auto wal = WriteAheadLog::Open(options.data_dir + "/wal.log", options.sync_wal);
    if (!wal.ok()) return wal.status();
    engine->wal_ = std::move(wal.value());

    if (Status status = engine->Recover(); !status.ok()) return status;
    return engine;
}

StorageEngine::~StorageEngine() {
    if (!db_) return;
    if (wal_) {
        if (Status status = Checkpoint(); !status.ok()) {
            DOS_LOG(kWarn) << "checkpoint on close failed: " << status.ToString();
        }
    }
    for (auto* handle : {default_cf_, meta_cf_, data_cf_, hint_cf_}) {
        if (handle) db_->DestroyColumnFamilyHandle(handle);
    }
}

Status StorageEngine::Recover() {
    size_t replayed = 0;
    Status status = wal_->Replay([&](std::string_view entry) {
        ++replayed;
        return Apply(entry);
    });
    if (!status.ok()) return status;
    if (replayed > 0) DOS_LOG(kInfo) << "recovered " << replayed << " entries from the wal";
    return Checkpoint();
}

// Applies one log entry to RocksDB. Entries are replayed in log order and every
// operation is idempotent, so replaying a prefix twice is harmless.
Status StorageEngine::Apply(std::string_view entry) {
    Decoder decoder(entry);
    uint8_t op = 0;
    std::string_view target;
    std::string_view encoded_meta;
    std::string_view data;
    ObjectMeta meta;
    if (!decoder.GetU8(&op) || !decoder.GetBytes(&target) || !decoder.GetBytes(&encoded_meta) ||
        !decoder.GetBytes(&data) || !DecodeMeta(encoded_meta, &meta)) {
        return Status::Corruption("malformed wal entry");
    }

    rocksdb::WriteBatch batch;
    switch (static_cast<Op>(op)) {
        case Op::kPutObject:
            batch.Put(meta_cf_, meta.key, ToSlice(encoded_meta));
            batch.Put(data_cf_, meta.key, ToSlice(data));
            break;
        case Op::kPutHint: {
            std::string value;
            PutBytes(&value, encoded_meta);
            PutBytes(&value, data);
            batch.Put(hint_cf_, HintKey(target, meta.key), value);
            break;
        }
        case Op::kRemoveHint:
            batch.Delete(hint_cf_, HintKey(target, meta.key));
            break;
        case Op::kPurge:
            batch.Delete(meta_cf_, meta.key);
            batch.Delete(data_cf_, meta.key);
            break;
        default:
            return Status::Corruption("unknown wal operation");
    }

    rocksdb::WriteOptions write;
    write.disableWAL = true;
    return FromRocks(db_->Write(write, &batch));
}

// Logs then applies. The caller holds the key's stripe lock and the checkpoint
// lock in shared mode.
Status StorageEngine::Commit(const std::string& log_entry) {
    if (Status status = wal_->Append(log_entry); !status.ok()) return status;
    return Apply(log_entry);
}

Status StorageEngine::Put(const ObjectRecord& record) {
    if (record.meta.key.empty()) return Status::InvalidArgument("key must not be empty");
    if (Status status = VerifyRecord(record); !status.ok()) return status;
    {
        std::shared_lock checkpoint(checkpoint_mutex_);
        auto key_lock = locks_.Lock(record.meta.key);
        auto current = Head(record.meta.key);
        if (current.ok() && current.value().version >= record.meta.version) {
            // A replica repairing bit rot resends the same version, so overwrite
            // only when our copy of it no longer passes verification.
            const bool damaged = current.value().version == record.meta.version &&
                                 Get(record.meta.key).status().code() == Code::kCorruption;
            if (!damaged) return Status::Ok();
        } else if (!current.ok() && current.status().code() == Code::kIOError) {
            return current.status();
        }
        if (Status status = Commit(EncodePut(Op::kPutObject, "", record)); !status.ok()) {
            return status;
        }
    }
    MaybeCheckpoint();
    return Status::Ok();
}

Result<ObjectMeta> StorageEngine::Head(std::string_view key) const {
    std::string value;
    const auto status = db_->Get(rocksdb::ReadOptions(), meta_cf_, ToSlice(key), &value);
    if (!status.ok()) return FromRocks(status);
    ObjectMeta meta;
    if (!DecodeMeta(value, &meta)) return Status::Corruption("bad metadata");
    return meta;
}

Result<ObjectRecord> StorageEngine::Get(std::string_view key) const {
    // Metadata and data are read from one snapshot so a concurrent overwrite
    // can never pair old metadata with new data. Readers take no locks.
    rocksdb::ReadOptions read;
    read.snapshot = db_->GetSnapshot();
    std::string meta_value;
    std::string data;
    auto status = db_->Get(read, meta_cf_, ToSlice(key), &meta_value);
    if (status.ok()) status = db_->Get(read, data_cf_, ToSlice(key), &data);
    db_->ReleaseSnapshot(read.snapshot);
    if (!status.ok()) return FromRocks(status);

    ObjectRecord record;
    if (!DecodeMeta(meta_value, &record.meta)) return Status::Corruption("bad metadata");
    record.data = std::make_shared<const std::string>(std::move(data));
    if (Status verified = VerifyRecord(record); !verified.ok()) return verified;
    return record;
}

std::vector<ObjectMeta> StorageEngine::Scan(std::string_view after, size_t limit) const {
    std::vector<ObjectMeta> result;
    std::unique_ptr<rocksdb::Iterator> it(db_->NewIterator(rocksdb::ReadOptions(), meta_cf_));
    it->Seek(ToSlice(after));
    if (it->Valid() && !after.empty() && it->key() == ToSlice(after)) it->Next();
    for (; it->Valid() && result.size() < limit; it->Next()) {
        ObjectMeta meta;
        if (DecodeMeta({it->value().data(), it->value().size()}, &meta)) {
            result.push_back(std::move(meta));
        }
    }
    return result;
}

size_t StorageEngine::PurgeTombstones(uint64_t older_than_millis) {
    auto expired = [&](const ObjectMeta& meta) {
        return meta.tombstone && HybridClock::PhysicalMillis(meta.version) < older_than_millis;
    };
    size_t purged = 0;
    std::string cursor;
    for (;;) {
        const auto page = Scan(cursor, 512);
        if (page.empty()) break;
        cursor = page.back().key;
        for (const auto& candidate : page) {
            if (!expired(candidate)) continue;
            std::shared_lock checkpoint(checkpoint_mutex_);
            auto key_lock = locks_.Lock(candidate.key);
            auto current = Head(candidate.key);
            if (!current.ok() || !expired(current.value())) continue;
            ObjectRecord record;
            record.meta = current.value();
            if (Commit(EncodePut(Op::kPurge, "", record)).ok()) ++purged;
        }
    }
    return purged;
}

Status StorageEngine::PutHint(const std::string& target, const ObjectRecord& record) {
    {
        std::shared_lock checkpoint(checkpoint_mutex_);
        const std::string hint_key = HintKey(target, record.meta.key);
        auto key_lock = locks_.Lock(hint_key);
        std::string existing;
        const auto status = db_->Get(rocksdb::ReadOptions(), hint_cf_, hint_key, &existing);
        if (status.ok()) {
            Decoder decoder(existing);
            std::string_view encoded;
            ObjectMeta meta;
            if (decoder.GetBytes(&encoded) && DecodeMeta(encoded, &meta) &&
                meta.version >= record.meta.version) {
                return Status::Ok();
            }
        }
        if (Status s = Commit(EncodePut(Op::kPutHint, target, record)); !s.ok()) return s;
    }
    MaybeCheckpoint();
    return Status::Ok();
}

std::vector<Hint> StorageEngine::HintsFor(const std::string& target, size_t limit) const {
    std::vector<Hint> hints;
    const std::string prefix = HintKey(target, "");
    std::unique_ptr<rocksdb::Iterator> it(db_->NewIterator(rocksdb::ReadOptions(), hint_cf_));
    for (it->Seek(prefix); it->Valid() && it->key().starts_with(prefix) && hints.size() < limit;
         it->Next()) {
        Decoder decoder({it->value().data(), it->value().size()});
        std::string_view encoded;
        std::string_view data;
        Hint hint;
        hint.target = target;
        if (!decoder.GetBytes(&encoded) || !decoder.GetBytes(&data) ||
            !DecodeMeta(encoded, &hint.record.meta)) {
            continue;
        }
        hint.record.data = std::make_shared<const std::string>(data);
        hints.push_back(std::move(hint));
    }
    return hints;
}

Status StorageEngine::RemoveHint(const std::string& target, const std::string& key,
                                 uint64_t version) {
    std::shared_lock checkpoint(checkpoint_mutex_);
    const std::string hint_key = HintKey(target, key);
    auto key_lock = locks_.Lock(hint_key);
    std::string existing;
    const auto status = db_->Get(rocksdb::ReadOptions(), hint_cf_, hint_key, &existing);
    if (status.IsNotFound()) return Status::Ok();
    if (!status.ok()) return FromRocks(status);

    Decoder decoder(existing);
    std::string_view encoded;
    ObjectRecord record;
    if (!decoder.GetBytes(&encoded) || !DecodeMeta(encoded, &record.meta)) {
        return Status::Corruption("bad hint");
    }
    if (record.meta.version != version) return Status::Ok();  // superseded meanwhile
    return Commit(EncodePut(Op::kRemoveHint, target, record));
}

size_t StorageEngine::HintCount() const {
    size_t count = 0;
    std::unique_ptr<rocksdb::Iterator> it(db_->NewIterator(rocksdb::ReadOptions(), hint_cf_));
    for (it->SeekToFirst(); it->Valid(); it->Next()) ++count;
    return count;
}

void StorageEngine::MaybeCheckpoint() {
    if (wal_->SizeBytes() < options_.checkpoint_bytes) return;
    if (Status status = Checkpoint(); !status.ok()) {
        DOS_LOG(kError) << "checkpoint failed: " << status.ToString();
    }
}

Status StorageEngine::Checkpoint() {
    std::unique_lock lock(checkpoint_mutex_);
    if (wal_->SizeBytes() == 0) return Status::Ok();
    const auto flushed =
        db_->Flush(rocksdb::FlushOptions(), {default_cf_, meta_cf_, data_cf_, hint_cf_});
    if (!flushed.ok()) return FromRocks(flushed);
    return wal_->Reset();
}

}  // namespace dos
