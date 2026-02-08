#include "dos/server/object_service.h"

#include "dos/net/convert.h"
#include "dos/server/replica_service.h"

namespace dos {

// Holds one in-flight slot for the lifetime of a request.
class ObjectService::Admission {
public:
    Admission(std::atomic<int>* counter, int limit)
        : counter_(counter), admitted_(counter->fetch_add(1) < limit) {}
    ~Admission() { counter_->fetch_sub(1); }

    explicit operator bool() const { return admitted_; }

private:
    std::atomic<int>* const counter_;
    const bool admitted_;
};

namespace {

grpc::Status Busy() { return ToGrpc(Status::ResourceExhausted("too many requests in flight")); }

}  // namespace

grpc::Status ObjectService::Put(grpc::ServerContext*, grpc::ServerReader<v1::PutRequest>* reader,
                                v1::PutReply* reply) {
    const Admission admission(&in_flight_, config_.max_inflight_requests);
    if (!admission) return Busy();

    std::string key;
    std::string content_type;
    std::string data;
    Consistency level = Consistency::kDefault;
    bool first = true;
    v1::PutRequest request;
    while (reader->Read(&request)) {
        if (first) {
            key = request.key();
            content_type = request.content_type();
            level = FromProto(request.consistency());
            first = false;
        }
        if (data.size() + request.data().size() > config_.max_object_bytes) {
            return ToGrpc(Status::InvalidArgument("object is too large"));
        }
        data.append(request.data());
    }

    const auto result = coordinator_->Put(key, std::move(data), content_type, level);
    if (!result.ok()) return ToGrpc(result.status());
    ToProto(result.value().meta, reply->mutable_meta());
    reply->set_replicas_acked(result.value().replicas_acked);
    return grpc::Status::OK;
}

grpc::Status ObjectService::Get(grpc::ServerContext*, const v1::GetRequest* request,
                                grpc::ServerWriter<v1::ObjectChunk>* writer) {
    const Admission admission(&in_flight_, config_.max_inflight_requests);
    if (!admission) return Busy();
    const auto record = coordinator_->Get(request->key(), FromProto(request->consistency()));
    if (!record.ok()) return ToGrpc(record.status());
    return WriteRecord(record.value(), config_.chunk_bytes, writer);
}

grpc::Status ObjectService::Delete(grpc::ServerContext*, const v1::DeleteRequest* request,
                                   v1::DeleteReply* reply) {
    const Admission admission(&in_flight_, config_.max_inflight_requests);
    if (!admission) return Busy();
    const auto result = coordinator_->Delete(request->key(), FromProto(request->consistency()));
    if (!result.ok()) return ToGrpc(result.status());
    reply->set_version(result.value().meta.version);
    reply->set_replicas_acked(result.value().replicas_acked);
    return grpc::Status::OK;
}

grpc::Status ObjectService::Head(grpc::ServerContext*, const v1::GetRequest* request,
                                 v1::ObjectMeta* reply) {
    const Admission admission(&in_flight_, config_.max_inflight_requests);
    if (!admission) return Busy();
    const auto meta = coordinator_->Head(request->key(), FromProto(request->consistency()));
    if (!meta.ok()) return ToGrpc(meta.status());
    ToProto(meta.value(), reply);
    return grpc::Status::OK;
}

grpc::Status ObjectService::ClusterStatus(grpc::ServerContext*, const v1::ClusterStatusRequest*,
                                          v1::ClusterStatusReply* reply) {
    reply->set_node_id(config_.node_id);
    for (const auto& member : membership_->Members()) {
        auto* out = reply->add_members();
        out->set_id(member.id);
        out->set_address(member.address);
        out->set_state(MemberStateName(member.state));
    }
    reply->set_pending_hints(engine_->HintCount());
    return grpc::Status::OK;
}

}  // namespace dos
