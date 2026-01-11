#include "dos/replication/routed_transport.h"

namespace dos {

RoutedTransport::RoutedTransport(std::string self_id, StorageEngine* engine, ThreadPool* pool,
                                 std::unique_ptr<ReplicaTransport> remote)
    : self_id_(std::move(self_id)), engine_(engine), pool_(pool), remote_(std::move(remote)) {}

void RoutedTransport::StoreAsync(const std::string& target, ObjectRecord record,
                                 StoreCallback done) {
    if (target != self_id_) return remote_->StoreAsync(target, std::move(record), std::move(done));
    const bool queued = pool_->Submit(
        [engine = engine_, record = std::move(record), done] { done(engine->Put(record)); });
    if (!queued) done(Status::Unavailable("node is shutting down"));
}

void RoutedTransport::HeadAsync(const std::string& target, const std::string& key,
                                HeadCallback done) {
    if (target != self_id_) return remote_->HeadAsync(target, key, std::move(done));
    const bool queued =
        pool_->Submit([engine = engine_, key, done] { done(engine->Head(key)); });
    if (!queued) done(Status::Unavailable("node is shutting down"));
}

Result<ObjectRecord> RoutedTransport::Fetch(const std::string& target, const std::string& key) {
    if (target != self_id_) return remote_->Fetch(target, key);
    return engine_->Get(key);
}

Result<std::vector<uint64_t>> RoutedTransport::Digest(const std::string& target,
                                                      uint32_t buckets) {
    return remote_->Digest(target, buckets);
}

Result<KeyVersions> RoutedTransport::ListBucket(const std::string& target, uint32_t buckets,
                                                uint32_t bucket) {
    return remote_->ListBucket(target, buckets, bucket);
}

Status RoutedTransport::Ping(const std::string& target) {
    return target == self_id_ ? Status::Ok() : remote_->Ping(target);
}

void RoutedTransport::Drain() { remote_->Drain(); }

}  // namespace dos
