#include "dos/net/convert.h"

namespace dos {

grpc::Status ToGrpc(const Status& status) {
    grpc::StatusCode code = grpc::StatusCode::UNKNOWN;
    switch (status.code()) {
        case Code::kOk:
            return grpc::Status::OK;
        case Code::kNotFound:
            code = grpc::StatusCode::NOT_FOUND;
            break;
        case Code::kCorruption:
            code = grpc::StatusCode::DATA_LOSS;
            break;
        case Code::kIOError:
            code = grpc::StatusCode::INTERNAL;
            break;
        case Code::kInvalidArgument:
            code = grpc::StatusCode::INVALID_ARGUMENT;
            break;
        case Code::kUnavailable:
            code = grpc::StatusCode::UNAVAILABLE;
            break;
        case Code::kResourceExhausted:
            code = grpc::StatusCode::RESOURCE_EXHAUSTED;
            break;
    }
    return {code, status.message()};
}

Status FromGrpc(const grpc::Status& status) {
    const std::string& message = status.error_message();
    switch (status.error_code()) {
        case grpc::StatusCode::OK:
            return Status::Ok();
        case grpc::StatusCode::NOT_FOUND:
            return Status::NotFound(message);
        case grpc::StatusCode::DATA_LOSS:
            return Status::Corruption(message);
        case grpc::StatusCode::INTERNAL:
            return Status::IOError(message);
        case grpc::StatusCode::INVALID_ARGUMENT:
            return Status::InvalidArgument(message);
        case grpc::StatusCode::RESOURCE_EXHAUSTED:
            return Status::ResourceExhausted(message);
        default:
            return Status::Unavailable(message);
    }
}

void ToProto(const ObjectMeta& meta, v1::ObjectMeta* out) {
    out->set_key(meta.key);
    out->set_version(meta.version);
    out->set_size(meta.size);
    out->set_crc32c(meta.crc32c);
    out->set_tombstone(meta.tombstone);
    out->set_content_type(meta.content_type);
}

ObjectMeta FromProto(const v1::ObjectMeta& meta) {
    ObjectMeta out;
    out.key = meta.key();
    out.version = meta.version();
    out.size = meta.size();
    out.crc32c = meta.crc32c();
    out.tombstone = meta.tombstone();
    out.content_type = meta.content_type();
    return out;
}

Consistency FromProto(v1::Consistency level) {
    switch (level) {
        case v1::CONSISTENCY_ONE:
            return Consistency::kOne;
        case v1::CONSISTENCY_QUORUM:
            return Consistency::kQuorum;
        case v1::CONSISTENCY_ALL:
            return Consistency::kAll;
        default:
            return Consistency::kDefault;
    }
}

}  // namespace dos
