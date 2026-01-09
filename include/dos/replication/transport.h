#pragma once

#include <cstdint>
#include <functional>
#include <future>
#include <string>
#include <utility>
#include <vector>

#include "dos/common/status.h"
#include "dos/storage/record.h"

namespace dos {

using KeyVersions = std::vector<std::pair<std::string, uint64_t>>;

// How one node talks to replicas. Writes and metadata reads are asynchronous so
// the coordinator can contact every replica at once; callbacks run exactly once,
// on a transport thread.
class ReplicaTransport {
public:
    using StoreCallback = std::function<void(Status)>;
    using HeadCallback = std::function<void(Result<ObjectMeta>)>;

    virtual ~ReplicaTransport() = default;

    virtual void StoreAsync(const std::string& target, ObjectRecord record, StoreCallback done) = 0;
    virtual void HeadAsync(const std::string& target, const std::string& key, HeadCallback done) = 0;

    virtual Result<ObjectRecord> Fetch(const std::string& target, const std::string& key) = 0;
    virtual Result<std::vector<uint64_t>> Digest(const std::string& target, uint32_t buckets) = 0;
    virtual Result<KeyVersions> ListBucket(const std::string& target, uint32_t buckets,
                                           uint32_t bucket) = 0;
    virtual Status Ping(const std::string& target) = 0;

    // Blocks until no asynchronous call is outstanding.
    virtual void Drain() {}

    // Convenience for background work that wants one write at a time.
    Status Store(const std::string& target, ObjectRecord record) {
        auto promise = std::make_shared<std::promise<Status>>();
        auto future = promise->get_future();
        StoreAsync(target, std::move(record),
                   [promise](Status status) { promise->set_value(std::move(status)); });
        return future.get();
    }
};

}  // namespace dos
