#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "dos.grpc.pb.h"
#include "dos/common/status.h"

namespace dos {

// Blocking client. Given several node addresses it fails over to the next one
// when a node is unreachable.
class Client {
public:
    explicit Client(const std::vector<std::string>& addresses,
                    std::chrono::milliseconds timeout = std::chrono::milliseconds(10000));

    Result<v1::PutReply> Put(const std::string& key, const std::string& data,
                             const std::string& content_type = "",
                             v1::Consistency level = v1::CONSISTENCY_DEFAULT);
    Result<std::string> Get(const std::string& key,
                            v1::Consistency level = v1::CONSISTENCY_DEFAULT);
    Status Delete(const std::string& key, v1::Consistency level = v1::CONSISTENCY_DEFAULT);
    Result<v1::ObjectMeta> Head(const std::string& key,
                                v1::Consistency level = v1::CONSISTENCY_DEFAULT);
    Result<v1::ClusterStatusReply> ClusterStatus();

private:
    template <typename Call>
    Status WithFailover(Call call);

    const std::chrono::milliseconds timeout_;
    std::vector<std::unique_ptr<v1::ObjectStore::Stub>> stubs_;
    size_t preferred_ = 0;
};

}  // namespace dos
