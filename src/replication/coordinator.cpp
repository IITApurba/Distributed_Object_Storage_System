#include "dos/replication/coordinator.h"

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <optional>

#include "dos/common/logging.h"

namespace dos {

int RequiredReplicas(Consistency level, int replicas, int configured) {
    switch (level) {
        case Consistency::kOne:
            return 1;
        case Consistency::kQuorum:
            return replicas / 2 + 1;
        case Consistency::kAll:
            return replicas;
        case Consistency::kDefault:
            break;
    }
    return configured;
}

struct Coordinator::ReadState {
    struct Reply {
        std::string target;
        std::optional<ObjectMeta> meta;  // empty when the replica has no copy
    };

    std::string key;
    std::vector<std::string> targets;

    std::mutex mutex;
    std::condition_variable changed;
    std::vector<Reply> replies;  // successful answers only
    size_t finished = 0;

    // Caller holds the mutex.
    std::optional<ObjectMeta> Newest() const {
        std::optional<ObjectMeta> newest;
        for (const auto& reply : replies) {
            if (reply.meta && (!newest || reply.meta->version > newest->version)) {
                newest = reply.meta;
            }
        }
        return newest;
    }
};

Coordinator::Coordinator(Dependencies deps, ReplicationConfig config,
                         std::chrono::milliseconds timeout)
    : deps_(deps),
      config_(config),
      timeout_(timeout),
      repairs_(std::make_unique<RepairQueue>(
          [this](const std::string& key, const std::string& target) { Repair(key, target); })) {}

Coordinator::~Coordinator() { repairs_->Stop(); }

Result<WriteResult> Coordinator::Put(const std::string& key, std::string data,
                                     const std::string& content_type, Consistency level) {
    if (key.empty()) return Status::InvalidArgument("key must not be empty");
    return Replicate(MakeRecord(key, std::move(data), deps_.clock->Now(), content_type), level);
}

Result<WriteResult> Coordinator::Delete(const std::string& key, Consistency level) {
    if (key.empty()) return Status::InvalidArgument("key must not be empty");
    return Replicate(MakeTombstone(key, deps_.clock->Now()), level);
}

void Coordinator::StoreHint(const std::string& target, const ObjectRecord& record) {
    if (target == deps_.membership->self_id()) return;
    // Writing the hint touches disk, so keep it off the transport thread.
    deps_.pool->Submit([engine = deps_.engine, target, record] {
        if (Status status = engine->PutHint(target, record); !status.ok()) {
            DOS_LOG(kError) << "could not store hint for " << target << ": " << status.ToString();
        }
    });
}

Result<WriteResult> Coordinator::Replicate(ObjectRecord record, Consistency level) {
    const auto targets = deps_.ring->PreferenceList(record.meta.key, config_.replicas);
    const int required = RequiredReplicas(level, config_.replicas, config_.write_quorum);
    if (static_cast<int>(targets.size()) < required) {
        return Status::Unavailable("not enough nodes in the ring");
    }

    // Shared with the callbacks, which may outlive this request: once enough
    // replicas acknowledge, the remaining writes finish in the background.
    struct WriteState {
        std::mutex mutex;
        std::condition_variable changed;
        int acked = 0;
        int failed = 0;
    };
    auto state = std::make_shared<WriteState>();

    for (const auto& target : targets) {
        if (!deps_.membership->IsReachable(target)) {
            StoreHint(target, record);
            std::lock_guard<std::mutex> lock(state->mutex);
            ++state->failed;
            continue;
        }
        deps_.transport->StoreAsync(target, record, [this, state, target, record](Status status) {
            if (!status.ok()) {
                DOS_LOG(kWarn) << "replica " << target << " rejected '" << record.meta.key
                               << "': " << status.ToString();
                StoreHint(target, record);
            }
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                ++(status.ok() ? state->acked : state->failed);
            }
            state->changed.notify_all();
        });
    }

    const int total = static_cast<int>(targets.size());
    std::unique_lock<std::mutex> lock(state->mutex);
    state->changed.wait_for(lock, timeout_, [&] {
        return state->acked >= required || total - state->failed < required;
    });
    if (state->acked < required) {
        return Status::Unavailable("write reached " + std::to_string(state->acked) + " of " +
                                   std::to_string(required) + " required replicas");
    }
    return WriteResult{record.meta, state->acked};
}

Result<std::shared_ptr<Coordinator::ReadState>> Coordinator::QueryReplicas(const std::string& key,
                                                                           Consistency level) {
    if (key.empty()) return Status::InvalidArgument("key must not be empty");
    auto state = std::make_shared<ReadState>();
    state->key = key;
    state->targets = deps_.ring->PreferenceList(key, config_.replicas);
    const size_t required = static_cast<size_t>(
        RequiredReplicas(level, config_.replicas, config_.read_quorum));
    const size_t total = state->targets.size();
    if (total < required) return Status::Unavailable("not enough nodes in the ring");

    // Count the dead replicas before contacting anyone, so that whichever reply
    // arrives last can tell that it is the last.
    std::vector<std::string> reachable;
    for (const auto& target : state->targets) {
        if (deps_.membership->IsReachable(target)) reachable.push_back(target);
    }
    state->finished = total - reachable.size();

    for (const auto& target : reachable) {
        deps_.transport->HeadAsync(target, key, [this, state, target](Result<ObjectMeta> result) {
            bool last = false;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (result.ok()) {
                    state->replies.push_back({target, result.value()});
                } else if (result.status().code() == Code::kNotFound) {
                    state->replies.push_back({target, std::nullopt});
                }
                last = ++state->finished == state->targets.size();
            }
            state->changed.notify_all();
            if (last) ScheduleRepairs(*state);
        });
    }

    std::unique_lock<std::mutex> lock(state->mutex);
    state->changed.wait_for(lock, timeout_, [&] {
        return state->replies.size() >= required ||
               state->replies.size() + (total - state->finished) < required;
    });
    if (state->replies.size() < required) {
        return Status::Unavailable("read reached " + std::to_string(state->replies.size()) +
                                   " of " + std::to_string(required) + " required replicas");
    }
    return state;
}

// Read repair: any replica that answered with an older copy, or none, is fixed.
void Coordinator::ScheduleRepairs(const ReadState& state) {
    // Called after the final reply, so nothing else is writing to `replies`.
    const auto newest = state.Newest();
    if (!newest) return;
    for (const auto& reply : state.replies) {
        if (!reply.meta || reply.meta->version < newest->version) {
            repairs_->Enqueue(state.key, reply.target);
        }
    }
}

void Coordinator::Repair(const std::string& key, const std::string& target) {
    std::optional<ObjectRecord> best;
    for (const auto& source : deps_.ring->PreferenceList(key, config_.replicas)) {
        if (source == target || !deps_.membership->IsReachable(source)) continue;
        auto fetched = deps_.transport->Fetch(source, key);
        if (fetched.ok() && (!best || fetched.value().meta.version > best->meta.version)) {
            best = std::move(fetched.value());
        }
    }
    if (!best) return;
    if (Status status = deps_.transport->Store(target, std::move(*best)); !status.ok()) {
        DOS_LOG(kWarn) << "repair of '" << key << "' on " << target
                       << " failed: " << status.ToString();
    }
}

Result<ObjectMeta> Coordinator::Head(const std::string& key, Consistency level) {
    auto state = QueryReplicas(key, level);
    if (!state.ok()) return state.status();
    std::optional<ObjectMeta> newest;
    {
        std::lock_guard<std::mutex> lock(state.value()->mutex);
        newest = state.value()->Newest();
    }
    if (!newest || newest->tombstone) return Status::NotFound("no object '" + key + "'");
    deps_.clock->Observe(newest->version);
    return *newest;
}

Result<ObjectRecord> Coordinator::Get(const std::string& key, Consistency level) {
    auto queried = QueryReplicas(key, level);
    if (!queried.ok()) return queried.status();
    ReadState& state = *queried.value();

    std::optional<ObjectMeta> newest;
    std::vector<std::string> candidates;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        newest = state.Newest();
        if (newest) {
            for (const auto& reply : state.replies) {
                if (reply.meta && reply.meta->version == newest->version) {
                    candidates.push_back(reply.target);
                }
            }
        }
    }
    if (!newest || newest->tombstone) return Status::NotFound("no object '" + key + "'");
    deps_.clock->Observe(newest->version);

    // Prefer the local copy, then the other holders, then the remaining replicas
    // in case every holder that answered turns out to be damaged.
    std::stable_partition(candidates.begin(), candidates.end(), [&](const std::string& id) {
        return id == deps_.membership->self_id();
    });
    for (const auto& target : state.targets) {
        if (std::find(candidates.begin(), candidates.end(), target) == candidates.end() &&
            deps_.membership->IsReachable(target)) {
            candidates.push_back(target);
        }
    }

    std::vector<std::string> damaged;
    for (const auto& target : candidates) {
        auto fetched = deps_.transport->Fetch(target, key);
        Status status = fetched.ok() ? VerifyRecord(fetched.value()) : fetched.status();
        if (status.code() == Code::kCorruption) {
            DOS_LOG(kWarn) << "corrupt copy of '" << key << "' on " << target;
            damaged.push_back(target);
        }
        if (!status.ok() || fetched.value().meta.version < newest->version) continue;
        for (const auto& bad : damaged) repairs_->Enqueue(key, bad);
        if (fetched.value().meta.tombstone) return Status::NotFound("no object '" + key + "'");
        return std::move(fetched.value());
    }
    return Status::Unavailable("no replica could return an intact copy of '" + key + "'");
}

}  // namespace dos
