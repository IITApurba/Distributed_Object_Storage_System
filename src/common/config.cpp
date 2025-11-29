#include "dos/common/config.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <set>

namespace dos {
namespace {

const char* const kFlagNames[] = {
    "node-id",           "listen",      "data-dir",     "peers",
    "replicas",          "write-quorum", "read-quorum", "virtual-nodes",
    "io-threads",        "max-inflight", "rpc-timeout-ms", "sync-wal",
    "anti-entropy-ms",   "hint-interval-ms",
};

std::string EnvName(const std::string& flag) {
    std::string name = "DOS_";
    for (const char c : flag) {
        name.push_back(c == '-' ? '_' : static_cast<char>(std::toupper(c)));
    }
    return name;
}

bool ParseNumber(const std::string& text, long* out) {
    if (text.empty()) return false;
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (*end != '\0' || value < 0 || value > 1000000000L) return false;
    *out = value;
    return true;
}

}  // namespace

Result<std::vector<PeerConfig>> ParsePeers(const std::string& text) {
    std::vector<PeerConfig> peers;
    std::set<std::string> ids;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(',', start);
        if (end == std::string::npos) end = text.size();
        const std::string entry = text.substr(start, end - start);
        const size_t equals = entry.find('=');
        if (equals == 0 || equals == std::string::npos || equals + 1 == entry.size()) {
            return Status::InvalidArgument("peer must look like id=host:port, got '" + entry + "'");
        }
        PeerConfig peer{entry.substr(0, equals), entry.substr(equals + 1)};
        if (!ids.insert(peer.id).second) {
            return Status::InvalidArgument("duplicate peer id '" + peer.id + "'");
        }
        peers.push_back(std::move(peer));
        start = end + 1;
    }
    return peers;
}

Result<NodeConfig> ParseNodeConfig(int argc, const char* const* argv) {
    std::map<std::string, std::string> flags;
    for (const char* name : kFlagNames) {
        if (const char* value = std::getenv(EnvName(name).c_str())) flags[name] = value;
    }
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const size_t equals = arg.find('=');
        if (arg.rfind("--", 0) != 0 || equals == std::string::npos) {
            return Status::InvalidArgument("expected --name=value, got '" + arg + "'");
        }
        const std::string name = arg.substr(2, equals - 2);
        if (std::find(std::begin(kFlagNames), std::end(kFlagNames), name) == std::end(kFlagNames)) {
            return Status::InvalidArgument("unknown flag --" + name);
        }
        flags[name] = arg.substr(equals + 1);
    }

    NodeConfig config;
    auto text = [&](const char* name, std::string* out) {
        if (auto it = flags.find(name); it != flags.end()) *out = it->second;
    };
    Status error;
    auto number = [&](const char* name, auto apply) {
        auto it = flags.find(name);
        if (it == flags.end()) return;
        long value = 0;
        if (!ParseNumber(it->second, &value)) {
            error = Status::InvalidArgument(std::string("--") + name + " needs a whole number");
            return;
        }
        apply(value);
    };

    text("node-id", &config.node_id);
    text("listen", &config.listen_address);
    text("data-dir", &config.data_dir);
    if (auto it = flags.find("peers"); it != flags.end()) {
        auto peers = ParsePeers(it->second);
        if (!peers.ok()) return peers.status();
        config.peers = std::move(peers.value());
    }
    number("replicas", [&](long v) { config.replication.replicas = static_cast<int>(v); });
    number("write-quorum", [&](long v) { config.replication.write_quorum = static_cast<int>(v); });
    number("read-quorum", [&](long v) { config.replication.read_quorum = static_cast<int>(v); });
    number("virtual-nodes", [&](long v) { config.virtual_nodes = static_cast<int>(v); });
    number("io-threads", [&](long v) { config.io_threads = static_cast<size_t>(v); });
    number("max-inflight", [&](long v) { config.max_inflight_requests = static_cast<int>(v); });
    number("rpc-timeout-ms", [&](long v) { config.rpc_timeout = std::chrono::milliseconds(v); });
    number("sync-wal", [&](long v) { config.sync_wal = v != 0; });
    number("anti-entropy-ms",
           [&](long v) { config.anti_entropy_interval = std::chrono::milliseconds(v); });
    number("hint-interval-ms",
           [&](long v) { config.hint_interval = std::chrono::milliseconds(v); });
    if (!error.ok()) return error;

    if (Status status = ValidateConfig(config); !status.ok()) return status;
    return config;
}

Status ValidateConfig(const NodeConfig& config) {
    const auto& r = config.replication;
    if (config.node_id.empty()) return Status::InvalidArgument("--node-id is required");
    if (r.replicas < 1) return Status::InvalidArgument("replicas must be at least 1");
    if (r.write_quorum < 1 || r.write_quorum > r.replicas) {
        return Status::InvalidArgument("write quorum must be between 1 and the replica count");
    }
    if (r.read_quorum < 1 || r.read_quorum > r.replicas) {
        return Status::InvalidArgument("read quorum must be between 1 and the replica count");
    }
    if (config.virtual_nodes < 1) return Status::InvalidArgument("virtual nodes must be positive");
    const bool listed = std::any_of(config.peers.begin(), config.peers.end(),
                                    [&](const PeerConfig& p) { return p.id == config.node_id; });
    if (!listed) return Status::InvalidArgument("--peers must include this node's id");
    if (static_cast<int>(config.peers.size()) < r.replicas) {
        return Status::InvalidArgument("cluster has fewer nodes than the replica count");
    }
    return Status::Ok();
}

}  // namespace dos
