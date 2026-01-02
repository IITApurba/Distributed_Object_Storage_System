#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "dos/common/config.h"

namespace dos {

enum class MemberState { kAlive, kSuspect, kDead };

const char* MemberStateName(MemberState state);

struct Member {
    std::string id;
    std::string address;
    MemberState state = MemberState::kAlive;
};

// Timeout-based failure detector over a fixed member list. A member's state
// depends only on how long ago it was last heard from.
class Membership {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;

    Membership(std::string self_id, const std::vector<PeerConfig>& peers,
               std::chrono::milliseconds suspect_after, std::chrono::milliseconds dead_after,
               Clock clock = std::chrono::steady_clock::now);

    void RecordHeartbeat(const std::string& id);

    MemberState StateOf(const std::string& id) const;
    // Suspect members are still tried; only dead ones are skipped.
    bool IsReachable(const std::string& id) const { return StateOf(id) != MemberState::kDead; }

    std::vector<Member> Members() const;
    const std::string& self_id() const { return self_id_; }

private:
    struct Entry {
        std::string address;
        std::chrono::steady_clock::time_point last_heard;
    };

    MemberState StateFor(const std::string& id, const Entry& entry) const;

    const std::string self_id_;
    const std::chrono::milliseconds suspect_after_;
    const std::chrono::milliseconds dead_after_;
    const Clock clock_;
    mutable std::mutex mutex_;
    std::map<std::string, Entry> members_;
};

}  // namespace dos
