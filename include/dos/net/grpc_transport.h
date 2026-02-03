#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "dos.grpc.pb.h"
#include "dos/common/config.h"
#include "dos/replication/transport.h"

namespace dos {

// ReplicaTransport over gRPC. One channel per peer is shared by all calls, and
// HTTP/2 multiplexes them.
class GrpcTransport : public ReplicaTransport {
public:
    GrpcTransport(std::string self_id, const std::vector<PeerConfig>& peers,
                  std::chrono::milliseconds timeout, size_t chunk_bytes, size_t max_object_bytes);
    ~GrpcTransport() override;

    void StoreAsync(const std::string& target, ObjectRecord record, StoreCallback done) override;
    void HeadAsync(const std::string& target, const std::string& key, HeadCallback done) override;
    Result<ObjectRecord> Fetch(const std::string& target, const std::string& key) override;
    Result<std::vector<uint64_t>> Digest(const std::string& target, uint32_t buckets) override;
    Result<KeyVersions> ListBucket(const std::string& target, uint32_t buckets,
                                   uint32_t bucket) override;
    Status Ping(const std::string& target) override;
    void Drain() override;

private:
    v1::Replica::Stub* StubFor(const std::string& target) const;
    void SetDeadline(grpc::ClientContext* context, std::chrono::milliseconds timeout) const;
    void Begin();
    void End();

    const std::string self_id_;
    const std::chrono::milliseconds timeout_;
    const size_t chunk_bytes_;
    const size_t max_object_bytes_;
    // Filled by the constructor and never changed, so reads need no lock.
    std::map<std::string, std::unique_ptr<v1::Replica::Stub>> stubs_;

    std::mutex mutex_;
    std::condition_variable idle_;
    size_t in_flight_ = 0;
};

}  // namespace dos
