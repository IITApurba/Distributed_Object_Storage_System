#pragma once

#include <memory>
#include <string>

#include "dos/common/thread_pool.h"
#include "dos/replication/transport.h"
#include "dos/storage/engine.h"

namespace dos {

// Serves calls addressed to this node straight from the local engine (on the I/O
// pool, so they run in parallel with remote calls) and forwards the rest.
class RoutedTransport : public ReplicaTransport {
public:
    RoutedTransport(std::string self_id, StorageEngine* engine, ThreadPool* pool,
                    std::unique_ptr<ReplicaTransport> remote);

    void StoreAsync(const std::string& target, ObjectRecord record, StoreCallback done) override;
    void HeadAsync(const std::string& target, const std::string& key, HeadCallback done) override;
    Result<ObjectRecord> Fetch(const std::string& target, const std::string& key) override;
    Result<std::vector<uint64_t>> Digest(const std::string& target, uint32_t buckets) override;
    Result<KeyVersions> ListBucket(const std::string& target, uint32_t buckets,
                                   uint32_t bucket) override;
    Status Ping(const std::string& target) override;
    void Drain() override;

private:
    const std::string self_id_;
    StorageEngine* const engine_;
    ThreadPool* const pool_;
    const std::unique_ptr<ReplicaTransport> remote_;
};

}  // namespace dos
