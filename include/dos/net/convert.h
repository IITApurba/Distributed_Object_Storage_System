#pragma once

#include <grpcpp/support/status.h>

#include "dos.pb.h"
#include "dos/common/status.h"
#include "dos/replication/coordinator.h"
#include "dos/storage/record.h"

namespace dos {

grpc::Status ToGrpc(const Status& status);
Status FromGrpc(const grpc::Status& status);

void ToProto(const ObjectMeta& meta, v1::ObjectMeta* out);
ObjectMeta FromProto(const v1::ObjectMeta& meta);

Consistency FromProto(v1::Consistency level);

}  // namespace dos
