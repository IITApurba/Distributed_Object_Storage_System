#include "dos/cluster/membership.h"

namespace dos {

const char* MemberStateName(MemberState state) {
    switch (state) {
        case MemberState::kAlive:
            return "alive";
        case MemberState::kSuspect:
            return "suspect";
        case MemberState::kDead:
            return "dead";
    }
    return "unknown";
}

Membership::Membership(std::string self_id, const std::vector<PeerConfig>& peers,
                       std::chrono::milliseconds suspect_after,
                       std::chrono::milliseconds dead_after, Clock clock)
    : self_id_(std::move(self_id)),
      suspect_after_(suspect_after),
      dead_after_(dead_after),
      clock_(std::move(clock)) {
    const auto now = clock_();
    for (const auto& peer : peers) members_[peer.id] = {peer.address, now};
}

void Membership::RecordHeartbeat(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = members_.find(id); it != members_.end()) it->second.last_heard = clock_();
}

MemberState Membership::StateFor(const std::string& id, const Entry& entry) const {
    if (id == self_id_) return MemberState::kAlive;
    const auto silence = clock_() - entry.last_heard;
    if (silence >= dead_after_) return MemberState::kDead;
    if (silence >= suspect_after_) return MemberState::kSuspect;
    return MemberState::kAlive;
}

MemberState Membership::StateOf(const std::string& id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = members_.find(id);
    return it == members_.end() ? MemberState::kDead : StateFor(id, it->second);
}

std::vector<Member> Membership::Members() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Member> result;
    result.reserve(members_.size());
    for (const auto& [id, entry] : members_) {
        result.push_back({id, entry.address, StateFor(id, entry)});
    }
    return result;
}

}  // namespace dos
