#include "dos/client/client.h"

#include <grpcpp/grpcpp.h>

#include <algorithm>

#include "dos/common/crc32c.h"
#include "dos/net/convert.h"

namespace dos {
namespace {

constexpr size_t kChunkBytes = 256 * 1024;

}  // namespace

Client::Client(const std::vector<std::string>& addresses, std::chrono::milliseconds timeout)
    : timeout_(timeout) {
    for (const auto& address : addresses) {
        stubs_.push_back(v1::ObjectStore::NewStub(
            grpc::CreateChannel(address, grpc::InsecureChannelCredentials())));
    }
}

template <typename Call>
Status Client::WithFailover(Call call) {
    Status status = Status::InvalidArgument("no server addresses");
    for (size_t attempt = 0; attempt < stubs_.size(); ++attempt) {
        const size_t index = (preferred_ + attempt) % stubs_.size();
        grpc::ClientContext context;
        context.set_deadline(std::chrono::system_clock::now() + timeout_);
        status = FromGrpc(call(stubs_[index].get(), &context));
        if (status.code() != Code::kUnavailable) {
            preferred_ = index;
            break;
        }
    }
    return status;
}

Result<v1::PutReply> Client::Put(const std::string& key, const std::string& data,
                                 const std::string& content_type, v1::Consistency level) {
    v1::PutReply reply;
    const Status status = WithFailover([&](auto* stub, grpc::ClientContext* context) {
        auto writer = stub->Put(context, &reply);
        size_t offset = 0;
        v1::PutRequest request;
        do {
            request.Clear();
            if (offset == 0) {
                request.set_key(key);
                request.set_content_type(content_type);
                request.set_consistency(level);
            }
            const size_t length = std::min(kChunkBytes, data.size() - offset);
            request.set_data(data.data() + offset, length);
            offset += length;
        } while (writer->Write(request) && offset < data.size());
        writer->WritesDone();
        return writer->Finish();
    });
    if (!status.ok()) return status;
    return reply;
}

Result<std::string> Client::Get(const std::string& key, v1::Consistency level) {
    std::string data;
    v1::ObjectMeta meta;
    const Status status = WithFailover([&](auto* stub, grpc::ClientContext* context) {
        data.clear();
        v1::GetRequest request;
        request.set_key(key);
        request.set_consistency(level);
        auto reader = stub->Get(context, request);
        v1::ObjectChunk chunk;
        while (reader->Read(&chunk)) {
            if (chunk.has_meta()) meta = chunk.meta();
            data.append(chunk.data());
        }
        return reader->Finish();
    });
    if (!status.ok()) return status;
    // End-to-end check: the bytes received match the checksum taken at write time.
    if (data.size() != meta.size() || Crc32c(data) != meta.crc32c()) {
        return Status::Corruption("downloaded object failed verification");
    }
    return data;
}

Status Client::Delete(const std::string& key, v1::Consistency level) {
    return WithFailover([&](auto* stub, grpc::ClientContext* context) {
        v1::DeleteRequest request;
        request.set_key(key);
        request.set_consistency(level);
        v1::DeleteReply reply;
        return stub->Delete(context, request, &reply);
    });
}

Result<v1::ObjectMeta> Client::Head(const std::string& key, v1::Consistency level) {
    v1::ObjectMeta reply;
    const Status status = WithFailover([&](auto* stub, grpc::ClientContext* context) {
        v1::GetRequest request;
        request.set_key(key);
        request.set_consistency(level);
        return stub->Head(context, request, &reply);
    });
    if (!status.ok()) return status;
    return reply;
}

Result<v1::ClusterStatusReply> Client::ClusterStatus() {
    v1::ClusterStatusReply reply;
    const Status status = WithFailover([&](auto* stub, grpc::ClientContext* context) {
        return stub->ClusterStatus(context, v1::ClusterStatusRequest(), &reply);
    });
    if (!status.ok()) return status;
    return reply;
}

}  // namespace dos
