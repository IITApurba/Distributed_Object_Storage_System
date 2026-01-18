#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "dos/cluster/membership.h"
#include "dos/common/config.h"
#include "dos/common/hlc.h"
#include "dos/common/thread_pool.h"
#include "dos/replication/repair_queue.h"
#include "dos/replication/transport.h"
#include "dos/ring/hash_ring.h"
#include "dos/storage/engine.h"

namespace dos {

// How many replicas must answer before a request succeeds.
enum class Consistency { kDefault, kOne, kQuorum, kAll };

int RequiredReplicas(Consistency level, int replicas, int configured);

struct WriteResult {
    ObjectMeta meta;
    int replicas_acked = 0;
};

// Runs client requests against the key's replica set. Every node has one, so any
// node can serve any request.
class Coordinator {
public:
    struct Dependencies {
        const HashRing* ring;
        const Membership* membership;
        ReplicaTransport* transport;
        StorageEngine* engine;  // where hints are kept
        ThreadPool* pool;
        HybridClock* clock;
    };

    Coordinator(Dependencies deps, ReplicationConfig config, std::chrono::milliseconds timeout);
    ~Coordinator();

    Result<WriteResult> Put(const std::string& key, std::string data,
                            const std::string& content_type,
                            Consistency level = Consistency::kDefault);
    Result<WriteResult> Delete(const std::string& key, Consistency level = Consistency::kDefault);
    Result<ObjectRecord> Get(const std::string& key, Consistency level = Consistency::kDefault);
    Result<ObjectMeta> Head(const std::string& key, Consistency level = Consistency::kDefault);

    void WaitForRepairs() { repairs_->WaitIdle(); }
    void StopRepairs() { repairs_->Stop(); }

private:
    struct ReadState;

    Result<WriteResult> Replicate(ObjectRecord record, Consistency level);
    void StoreHint(const std::string& target, const ObjectRecord& record);
    // Asks every replica for metadata and returns once `level` of them answered.
    Result<std::shared_ptr<ReadState>> QueryReplicas(const std::string& key, Consistency level);
    void ScheduleRepairs(const ReadState& state);
    void Repair(const std::string& key, const std::string& target);

    const Dependencies deps_;
    const ReplicationConfig config_;
    const std::chrono::milliseconds timeout_;
    std::unique_ptr<RepairQueue> repairs_;
};

}  // namespace dos
