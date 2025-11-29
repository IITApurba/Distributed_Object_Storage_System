#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

#include "dos/common/status.h"

namespace dos {

struct PeerConfig {
    std::string id;
    std::string address;  // host:port
};

struct ReplicationConfig {
    int replicas = 3;      // N
    int write_quorum = 2;  // W
    int read_quorum = 2;   // R
};

struct NodeConfig {
    std::string node_id;
    std::string listen_address = "0.0.0.0:7000";
    std::string data_dir = "data";
    std::vector<PeerConfig> peers;  // every member of the cluster, including this node

    ReplicationConfig replication;
    int virtual_nodes = 128;
    size_t io_threads = 16;
    int max_inflight_requests = 1024;
    size_t max_object_bytes = 64 * 1024 * 1024;
    size_t chunk_bytes = 256 * 1024;
    bool sync_wal = true;
    size_t wal_checkpoint_bytes = 64 * 1024 * 1024;

    std::chrono::milliseconds rpc_timeout{2000};
    std::chrono::milliseconds heartbeat_interval{500};
    std::chrono::milliseconds suspect_after{2000};
    std::chrono::milliseconds dead_after{6000};
    std::chrono::milliseconds hint_interval{2000};
    std::chrono::milliseconds anti_entropy_interval{30000};
    std::chrono::seconds tombstone_grace{24 * 3600};
};

// Parses "id=host:port,id=host:port".
Result<std::vector<PeerConfig>> ParsePeers(const std::string& text);

// Reads --name=value flags. Each flag can also come from a DOS_NAME environment
// variable; the command line wins.
Result<NodeConfig> ParseNodeConfig(int argc, const char* const* argv);

Status ValidateConfig(const NodeConfig& config);

}  // namespace dos
