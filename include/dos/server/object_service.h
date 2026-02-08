#pragma once

#include <atomic>

#include "dos.grpc.pb.h"
#include "dos/cluster/membership.h"
#include "dos/common/config.h"
#include "dos/replication/coordinator.h"
#include "dos/storage/engine.h"

namespace dos {

// Client-facing API. Requests beyond the in-flight limit are rejected right away
// instead of queueing without bound.
class ObjectService final : public v1::ObjectStore::Service {
public:
    ObjectService(const NodeConfig& config, Coordinator* coordinator, const Membership* membership,
                  const StorageEngine* engine)
        : config_(config), coordinator_(coordinator), membership_(membership), engine_(engine) {}

    grpc::Status Put(grpc::ServerContext* context, grpc::ServerReader<v1::PutRequest>* reader,
                     v1::PutReply* reply) override;
    grpc::Status Get(grpc::ServerContext* context, const v1::GetRequest* request,
                     grpc::ServerWriter<v1::ObjectChunk>* writer) override;
    grpc::Status Delete(grpc::ServerContext* context, const v1::DeleteRequest* request,
                        v1::DeleteReply* reply) override;
    grpc::Status Head(grpc::ServerContext* context, const v1::GetRequest* request,
                      v1::ObjectMeta* reply) override;
    grpc::Status ClusterStatus(grpc::ServerContext* context,
                               const v1::ClusterStatusRequest* request,
                               v1::ClusterStatusReply* reply) override;

private:
    class Admission;

    const NodeConfig& config_;
    Coordinator* const coordinator_;
    const Membership* const membership_;
    const StorageEngine* const engine_;
    std::atomic<int> in_flight_{0};
};

}  // namespace dos
