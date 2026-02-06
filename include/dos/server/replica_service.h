#pragma once

#include "dos.grpc.pb.h"
#include "dos/cluster/membership.h"
#include "dos/common/config.h"
#include "dos/common/hlc.h"
#include "dos/ring/hash_ring.h"
#include "dos/storage/engine.h"

namespace dos {

// Node-to-node API. These handlers only touch local state and never call other
// nodes, so coordinators cannot deadlock waiting on each other.
class ReplicaService final : public v1::Replica::Service {
public:
    ReplicaService(const NodeConfig& config, StorageEngine* engine, const HashRing* ring,
                   Membership* membership, HybridClock* clock)
        : config_(config), engine_(engine), ring_(ring), membership_(membership), clock_(clock) {}

    grpc::Status Store(grpc::ServerContext* context, grpc::ServerReader<v1::ObjectChunk>* reader,
                       v1::StoreReply* reply) override;
    grpc::Status Fetch(grpc::ServerContext* context, const v1::KeyRequest* request,
                       grpc::ServerWriter<v1::ObjectChunk>* writer) override;
    grpc::Status Head(grpc::ServerContext* context, const v1::KeyRequest* request,
                      v1::ObjectMeta* reply) override;
    grpc::Status Digest(grpc::ServerContext* context, const v1::DigestRequest* request,
                        v1::DigestReply* reply) override;
    grpc::Status ListBucket(grpc::ServerContext* context, const v1::BucketRequest* request,
                            v1::BucketReply* reply) override;
    grpc::Status Ping(grpc::ServerContext* context, const v1::PingRequest* request,
                      v1::PingReply* reply) override;

private:
    const NodeConfig& config_;
    StorageEngine* const engine_;
    const HashRing* const ring_;
    Membership* const membership_;
    HybridClock* const clock_;
};

// Sends a record as a sequence of chunks.
grpc::Status WriteRecord(const ObjectRecord& record, size_t chunk_bytes,
                         grpc::ServerWriter<v1::ObjectChunk>* writer);

}  // namespace dos
