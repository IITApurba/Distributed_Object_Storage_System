#include "dos/net/grpc_transport.h"

#include <grpcpp/grpcpp.h>

#include <algorithm>
#include <functional>

#include "dos/net/convert.h"

namespace dos {
namespace {

// Streams one object to a replica without blocking a thread. Deletes itself when
// the call completes.
class StoreCall : public grpc::ClientWriteReactor<v1::ObjectChunk> {
public:
    StoreCall(ObjectRecord record, size_t chunk_bytes, std::function<void(Status)> done)
        : record_(std::move(record)), chunk_bytes_(chunk_bytes), done_(std::move(done)) {}

    grpc::ClientContext* context() { return &context_; }

    void Start(v1::Replica::Stub* stub) {
        stub->async()->Store(&context_, &reply_, this);
        WriteNext();
        StartCall();
    }

    void OnWriteDone(bool ok) override {
        if (ok && offset_ < record_.bytes().size()) WriteNext();
    }

    void OnDone(const grpc::Status& status) override {
        done_(FromGrpc(status));
        delete this;
    }

private:
    void WriteNext() {
        const std::string_view data = record_.bytes();
        chunk_.Clear();
        if (offset_ == 0) ToProto(record_.meta, chunk_.mutable_meta());
        const size_t length = std::min(chunk_bytes_, data.size() - offset_);
        chunk_.set_data(data.data() + offset_, length);
        offset_ += length;
        if (offset_ < data.size()) {
            StartWrite(&chunk_);
        } else {
            StartWriteLast(&chunk_, grpc::WriteOptions());
        }
    }

    const ObjectRecord record_;
    const size_t chunk_bytes_;
    const std::function<void(Status)> done_;
    grpc::ClientContext context_;
    v1::StoreReply reply_;
    v1::ObjectChunk chunk_;
    size_t offset_ = 0;
};

}  // namespace

GrpcTransport::GrpcTransport(std::string self_id, const std::vector<PeerConfig>& peers,
                             std::chrono::milliseconds timeout, size_t chunk_bytes,
                             size_t max_object_bytes)
    : self_id_(std::move(self_id)),
      timeout_(timeout),
      chunk_bytes_(std::max<size_t>(chunk_bytes, 1)),
      max_object_bytes_(max_object_bytes) {
    grpc::ChannelArguments args;
    // Reconnect quickly when a failed peer comes back.
    args.SetInt(GRPC_ARG_INITIAL_RECONNECT_BACKOFF_MS, 100);
    args.SetInt(GRPC_ARG_MIN_RECONNECT_BACKOFF_MS, 100);
    args.SetInt(GRPC_ARG_MAX_RECONNECT_BACKOFF_MS, 1000);
    args.SetMaxReceiveMessageSize(64 * 1024 * 1024);
    for (const auto& peer : peers) {
        if (peer.id == self_id_) continue;
        stubs_[peer.id] = v1::Replica::NewStub(grpc::CreateCustomChannel(
            peer.address, grpc::InsecureChannelCredentials(), args));
    }
}

GrpcTransport::~GrpcTransport() { Drain(); }

v1::Replica::Stub* GrpcTransport::StubFor(const std::string& target) const {
    const auto it = stubs_.find(target);
    return it == stubs_.end() ? nullptr : it->second.get();
}

void GrpcTransport::SetDeadline(grpc::ClientContext* context,
                                std::chrono::milliseconds timeout) const {
    context->set_deadline(std::chrono::system_clock::now() + timeout);
}

void GrpcTransport::Begin() {
    std::lock_guard<std::mutex> lock(mutex_);
    ++in_flight_;
}

void GrpcTransport::End() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (--in_flight_ == 0) idle_.notify_all();
}

void GrpcTransport::Drain() {
    std::unique_lock<std::mutex> lock(mutex_);
    idle_.wait(lock, [this] { return in_flight_ == 0; });
}

void GrpcTransport::StoreAsync(const std::string& target, ObjectRecord record,
                               StoreCallback done) {
    auto* stub = StubFor(target);
    if (!stub) return done(Status::Unavailable("unknown node " + target));
    Begin();
    auto* call = new StoreCall(std::move(record), chunk_bytes_,
                               [this, done = std::move(done)](Status status) {
                                   done(std::move(status));
                                   End();
                               });
    SetDeadline(call->context(), timeout_);
    call->Start(stub);
}

void GrpcTransport::HeadAsync(const std::string& target, const std::string& key,
                              HeadCallback done) {
    auto* stub = StubFor(target);
    if (!stub) return done(Status::Unavailable("unknown node " + target));

    struct Call {
        grpc::ClientContext context;
        v1::KeyRequest request;
        v1::ObjectMeta reply;
    };
    auto call = std::make_shared<Call>();
    call->request.set_key(key);
    SetDeadline(&call->context, timeout_);
    Begin();
    stub->async()->Head(&call->context, &call->request, &call->reply,
                        [this, call, done = std::move(done)](grpc::Status status) {
                            if (status.ok()) {
                                done(FromProto(call->reply));
                            } else {
                                done(FromGrpc(status));
                            }
                            End();
                        });
}

Result<ObjectRecord> GrpcTransport::Fetch(const std::string& target, const std::string& key) {
    auto* stub = StubFor(target);
    if (!stub) return Status::Unavailable("unknown node " + target);

    grpc::ClientContext context;
    SetDeadline(&context, timeout_);
    v1::KeyRequest request;
    request.set_key(key);
    auto reader = stub->Fetch(&context, request);

    ObjectRecord record;
    std::string data;
    bool have_meta = false;
    v1::ObjectChunk chunk;
    while (reader->Read(&chunk)) {
        if (chunk.has_meta()) {
            record.meta = FromProto(chunk.meta());
            have_meta = true;
        }
        if (data.size() + chunk.data().size() > max_object_bytes_) {
            context.TryCancel();
            break;
        }
        data.append(chunk.data());
    }
    if (const auto status = reader->Finish(); !status.ok()) return FromGrpc(status);
    if (!have_meta) return Status::Corruption("replica sent no metadata");
    record.data = std::make_shared<const std::string>(std::move(data));
    if (Status verified = VerifyRecord(record); !verified.ok()) return verified;
    return record;
}

Result<std::vector<uint64_t>> GrpcTransport::Digest(const std::string& target, uint32_t buckets) {
    auto* stub = StubFor(target);
    if (!stub) return Status::Unavailable("unknown node " + target);
    grpc::ClientContext context;
    SetDeadline(&context, timeout_ * 5);  // a full scan on the far side
    v1::DigestRequest request;
    request.set_requester_id(self_id_);
    request.set_bucket_count(buckets);
    v1::DigestReply reply;
    if (const auto status = stub->Digest(&context, request, &reply); !status.ok()) {
        return FromGrpc(status);
    }
    return std::vector<uint64_t>(reply.buckets().begin(), reply.buckets().end());
}

Result<KeyVersions> GrpcTransport::ListBucket(const std::string& target, uint32_t buckets,
                                              uint32_t bucket) {
    auto* stub = StubFor(target);
    if (!stub) return Status::Unavailable("unknown node " + target);
    grpc::ClientContext context;
    SetDeadline(&context, timeout_ * 5);
    v1::BucketRequest request;
    request.set_requester_id(self_id_);
    request.set_bucket_count(buckets);
    request.set_bucket(bucket);
    v1::BucketReply reply;
    if (const auto status = stub->ListBucket(&context, request, &reply); !status.ok()) {
        return FromGrpc(status);
    }
    KeyVersions entries;
    entries.reserve(reply.entries_size());
    for (const auto& entry : reply.entries()) entries.emplace_back(entry.key(), entry.version());
    return entries;
}

Status GrpcTransport::Ping(const std::string& target) {
    auto* stub = StubFor(target);
    if (!stub) return Status::Unavailable("unknown node " + target);
    grpc::ClientContext context;
    SetDeadline(&context, std::min(timeout_, std::chrono::milliseconds(500)));
    v1::PingRequest request;
    request.set_sender_id(self_id_);
    v1::PingReply reply;
    if (const auto status = stub->Ping(&context, request, &reply); !status.ok()) {
        return FromGrpc(status);
    }
    if (reply.node_id() != target) return Status::Unavailable("unexpected node at that address");
    return Status::Ok();
}

}  // namespace dos
