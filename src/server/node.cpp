#include "dos/server/node.h"

#include <grpcpp/grpcpp.h>

#include "dos/common/logging.h"
#include "dos/net/grpc_transport.h"
#include "dos/replication/routed_transport.h"

namespace dos {

Node::Node(NodeConfig config) : config_(std::move(config)), ring_(config_.virtual_nodes) {}

Result<std::unique_ptr<Node>> Node::Start(NodeConfig config) {
    if (Status status = ValidateConfig(config); !status.ok()) return status;
    std::unique_ptr<Node> node(new Node(std::move(config)));
    if (Status status = node->Init(); !status.ok()) return status;
    return node;
}

Status Node::Init() {
    auto engine = StorageEngine::Open(
        {config_.data_dir, config_.sync_wal, config_.wal_checkpoint_bytes});
    if (!engine.ok()) return engine.status();
    engine_ = std::move(engine.value());

    for (const auto& peer : config_.peers) ring_.AddNode(peer.id);
    pool_ = std::make_unique<ThreadPool>(config_.io_threads);
    membership_ = std::make_unique<Membership>(config_.node_id, config_.peers,
                                               config_.suspect_after, config_.dead_after);
    transport_ = std::make_unique<RoutedTransport>(
        config_.node_id, engine_.get(), pool_.get(),
        std::make_unique<GrpcTransport>(config_.node_id, config_.peers, config_.rpc_timeout,
                                        config_.chunk_bytes, config_.max_object_bytes));
    coordinator_ = std::make_unique<Coordinator>(
        Coordinator::Dependencies{&ring_, membership_.get(), transport_.get(), engine_.get(),
                                  pool_.get(), &clock_},
        config_.replication, config_.rpc_timeout);
    handoff_ = std::make_unique<HintedHandoff>(engine_.get(), membership_.get(), transport_.get());
    anti_entropy_ = std::make_unique<AntiEntropy>(engine_.get(), &ring_, membership_.get(),
                                                  transport_.get(), config_.replication.replicas);
    replica_service_ = std::make_unique<ReplicaService>(config_, engine_.get(), &ring_,
                                                        membership_.get(), &clock_);
    object_service_ = std::make_unique<ObjectService>(config_, coordinator_.get(),
                                                      membership_.get(), engine_.get());

    grpc::ServerBuilder builder;
    builder.AddListeningPort(config_.listen_address, grpc::InsecureServerCredentials());
    // Fail loudly if another process already holds the port.
    builder.AddChannelArgument(GRPC_ARG_ALLOW_REUSEPORT, 0);
    builder.RegisterService(replica_service_.get());
    builder.RegisterService(object_service_.get());
    server_ = builder.BuildAndStart();
    if (!server_) return Status::IOError("cannot listen on " + config_.listen_address);

    const auto& r = config_.replication;
    if (r.write_quorum + r.read_quorum <= r.replicas) {
        DOS_LOG(kWarn) << "W + R <= N: reads may not see the latest acknowledged write";
    }
    StartBackgroundTasks();
    DOS_LOG(kInfo) << "node " << config_.node_id << " listening on " << config_.listen_address
                   << " (N=" << r.replicas << " W=" << r.write_quorum << " R=" << r.read_quorum
                   << ")";
    return Status::Ok();
}

void Node::StartBackgroundTasks() {
    heartbeat_task_.Start(config_.heartbeat_interval, [this] {
        // Pings go out in parallel so one unresponsive peer cannot delay the rest.
        std::vector<std::thread> pings;
        for (const auto& peer : config_.peers) {
            if (peer.id == config_.node_id) continue;
            pings.emplace_back([this, id = peer.id] {
                if (transport_->Ping(id).ok()) membership_->RecordHeartbeat(id);
            });
        }
        for (auto& ping : pings) ping.join();
    });
    handoff_task_.Start(config_.hint_interval, [this] { handoff_->RunOnce(); });
    anti_entropy_task_.Start(config_.anti_entropy_interval, [this] {
        anti_entropy_->RunOnce();
        const auto grace = std::chrono::duration_cast<std::chrono::milliseconds>(
            config_.tombstone_grace);
        engine_->PurgeTombstones(HybridClock::WallMillis() -
                                 static_cast<uint64_t>(grace.count()));
    });
}

// Shutdown order matters: stop the sources of new work, then wait for work in
// flight, and only then let the objects it uses be destroyed.
void Node::Stop() {
    if (stopped_) return;
    stopped_ = true;
    heartbeat_task_.Stop();
    handoff_task_.Stop();
    anti_entropy_task_.Stop();
    if (server_) server_->Shutdown(std::chrono::system_clock::now() + config_.rpc_timeout);
    if (coordinator_) coordinator_->StopRepairs();
    if (transport_) transport_->Drain();
    if (pool_) pool_->Shutdown();
}

Node::~Node() { Stop(); }

}  // namespace dos
