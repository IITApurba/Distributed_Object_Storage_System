#pragma once

#include <memory>

#include "dos/cluster/membership.h"
#include "dos/common/config.h"
#include "dos/common/hlc.h"
#include "dos/common/periodic_task.h"
#include "dos/common/thread_pool.h"
#include "dos/replication/anti_entropy.h"
#include "dos/replication/coordinator.h"
#include "dos/replication/hinted_handoff.h"
#include "dos/replication/transport.h"
#include "dos/ring/hash_ring.h"
#include "dos/server/object_service.h"
#include "dos/server/replica_service.h"
#include "dos/storage/engine.h"

namespace grpc {
class Server;
}

namespace dos {

// Wires up one storage node and owns everything in it.
class Node {
public:
    static Result<std::unique_ptr<Node>> Start(NodeConfig config);
    ~Node();

    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;

    void Stop();

    StorageEngine& engine() { return *engine_; }
    const Membership& membership() const { return *membership_; }

private:
    explicit Node(NodeConfig config);
    Status Init();
    void StartBackgroundTasks();

    const NodeConfig config_;
    HybridClock clock_;
    HashRing ring_;
    std::unique_ptr<StorageEngine> engine_;
    std::unique_ptr<ThreadPool> pool_;
    std::unique_ptr<Membership> membership_;
    std::unique_ptr<ReplicaTransport> transport_;
    std::unique_ptr<Coordinator> coordinator_;
    std::unique_ptr<HintedHandoff> handoff_;
    std::unique_ptr<AntiEntropy> anti_entropy_;
    std::unique_ptr<ReplicaService> replica_service_;
    std::unique_ptr<ObjectService> object_service_;
    std::unique_ptr<grpc::Server> server_;

    PeriodicTask heartbeat_task_;
    PeriodicTask handoff_task_;
    PeriodicTask anti_entropy_task_;
    bool stopped_ = false;
};

}  // namespace dos
