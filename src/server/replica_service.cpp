#include "dos/server/replica_service.h"

#include <algorithm>

#include "dos/net/convert.h"
#include "dos/replication/anti_entropy.h"

namespace dos {
namespace {

constexpr uint32_t kMaxBuckets = 4096;

}  // namespace

grpc::Status WriteRecord(const ObjectRecord& record, size_t chunk_bytes,
                         grpc::ServerWriter<v1::ObjectChunk>* writer) {
    const std::string_view data = record.bytes();
    size_t offset = 0;
    v1::ObjectChunk chunk;
    do {
        chunk.Clear();
        if (offset == 0) ToProto(record.meta, chunk.mutable_meta());
        const size_t length = std::min(chunk_bytes, data.size() - offset);
        chunk.set_data(data.data() + offset, length);
        offset += length;
        if (!writer->Write(chunk)) return {grpc::StatusCode::CANCELLED, "stream closed"};
    } while (offset < data.size());
    return grpc::Status::OK;
}

grpc::Status ReplicaService::Store(grpc::ServerContext*,
                                   grpc::ServerReader<v1::ObjectChunk>* reader, v1::StoreReply*) {
    ObjectRecord record;
    std::string data;
    bool have_meta = false;
    v1::ObjectChunk chunk;
    while (reader->Read(&chunk)) {
        if (chunk.has_meta()) {
            record.meta = FromProto(chunk.meta());
            have_meta = true;
            data.reserve(std::min<size_t>(record.meta.size, config_.max_object_bytes));
        }
        if (data.size() + chunk.data().size() > config_.max_object_bytes) {
            return ToGrpc(Status::InvalidArgument("object is too large"));
        }
        data.append(chunk.data());
    }
    if (!have_meta) return ToGrpc(Status::InvalidArgument("missing metadata"));
    record.data = std::make_shared<const std::string>(std::move(data));
    clock_->Observe(record.meta.version);
    // Put verifies the checksum, so data damaged in transit is rejected here.
    return ToGrpc(engine_->Put(record));
}

grpc::Status ReplicaService::Fetch(grpc::ServerContext*, const v1::KeyRequest* request,
                                   grpc::ServerWriter<v1::ObjectChunk>* writer) {
    const auto record = engine_->Get(request->key());
    if (!record.ok()) return ToGrpc(record.status());
    return WriteRecord(record.value(), config_.chunk_bytes, writer);
}

grpc::Status ReplicaService::Head(grpc::ServerContext*, const v1::KeyRequest* request,
                                  v1::ObjectMeta* reply) {
    const auto meta = engine_->Head(request->key());
    if (!meta.ok()) return ToGrpc(meta.status());
    ToProto(meta.value(), reply);
    return grpc::Status::OK;
}

grpc::Status ReplicaService::Digest(grpc::ServerContext*, const v1::DigestRequest* request,
                                    v1::DigestReply* reply) {
    if (request->bucket_count() == 0 || request->bucket_count() > kMaxBuckets) {
        return ToGrpc(Status::InvalidArgument("bad bucket count"));
    }
    for (const uint64_t digest :
         BucketDigests(*engine_, *ring_, config_.node_id, request->requester_id(),
                       config_.replication.replicas, request->bucket_count())) {
        reply->add_buckets(digest);
    }
    return grpc::Status::OK;
}

grpc::Status ReplicaService::ListBucket(grpc::ServerContext*, const v1::BucketRequest* request,
                                        v1::BucketReply* reply) {
    if (request->bucket_count() == 0 || request->bucket_count() > kMaxBuckets) {
        return ToGrpc(Status::InvalidArgument("bad bucket count"));
    }
    for (const auto& [key, version] : BucketEntries(
             *engine_, *ring_, config_.node_id, request->requester_id(),
             config_.replication.replicas, request->bucket_count(), request->bucket())) {
        auto* entry = reply->add_entries();
        entry->set_key(key);
        entry->set_version(version);
    }
    return grpc::Status::OK;
}

grpc::Status ReplicaService::Ping(grpc::ServerContext*, const v1::PingRequest* request,
                                  v1::PingReply* reply) {
    membership_->RecordHeartbeat(request->sender_id());
    reply->set_node_id(config_.node_id);
    return grpc::Status::OK;
}

}  // namespace dos
