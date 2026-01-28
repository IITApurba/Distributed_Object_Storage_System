#include "dos/replication/anti_entropy.h"

#include <algorithm>
#include <functional>
#include <unordered_map>

#include "dos/common/hash.h"
#include "dos/common/logging.h"

namespace dos {
namespace {

void ForEachShared(const StorageEngine& engine, const HashRing& ring, const std::string& self,
                   const std::string& peer, int replicas,
                   const std::function<void(const ObjectMeta&, uint64_t)>& visit) {
    std::string cursor;
    for (;;) {
        const auto page = engine.Scan(cursor, 1024);
        if (page.empty()) return;
        cursor = page.back().key;
        for (const auto& meta : page) {
            const auto owners = ring.PreferenceList(meta.key, replicas);
            const auto owns = [&](const std::string& id) {
                return std::find(owners.begin(), owners.end(), id) != owners.end();
            };
            if (owns(self) && owns(peer)) visit(meta, Hash64(meta.key));
        }
    }
}

}  // namespace

std::vector<uint64_t> BucketDigests(const StorageEngine& engine, const HashRing& ring,
                                    const std::string& self, const std::string& peer, int replicas,
                                    uint32_t buckets) {
    std::vector<uint64_t> digests(buckets, 0);
    ForEachShared(engine, ring, self, peer, replicas,
                  [&](const ObjectMeta& meta, uint64_t hash) {
                      // XOR keeps the digest independent of iteration order.
                      digests[hash % buckets] ^= Mix64(hash ^ Mix64(meta.version));
                  });
    return digests;
}

KeyVersions BucketEntries(const StorageEngine& engine, const HashRing& ring,
                          const std::string& self, const std::string& peer, int replicas,
                          uint32_t buckets, uint32_t bucket) {
    KeyVersions entries;
    ForEachShared(engine, ring, self, peer, replicas,
                  [&](const ObjectMeta& meta, uint64_t hash) {
                      if (hash % buckets == bucket) entries.emplace_back(meta.key, meta.version);
                  });
    return entries;
}

size_t AntiEntropy::RunOnce() {
    size_t pushed = 0;
    for (const auto& member : membership_->Members()) {
        if (member.id == membership_->self_id() || member.state != MemberState::kAlive) continue;
        pushed += SyncWith(member.id);
    }
    if (pushed > 0) DOS_LOG(kInfo) << "anti-entropy pushed " << pushed << " objects";
    return pushed;
}

size_t AntiEntropy::SyncWith(const std::string& peer) {
    const std::string& self = membership_->self_id();
    const auto theirs = transport_->Digest(peer, kBuckets);
    if (!theirs.ok() || theirs.value().size() != kBuckets) return 0;
    const auto ours = BucketDigests(*engine_, *ring_, self, peer, replicas_, kBuckets);

    size_t pushed = 0;
    for (uint32_t bucket = 0; bucket < kBuckets; ++bucket) {
        if (ours[bucket] == theirs.value()[bucket]) continue;
        const auto remote = transport_->ListBucket(peer, kBuckets, bucket);
        if (!remote.ok()) continue;
        const std::unordered_map<std::string, uint64_t> remote_versions(remote.value().begin(),
                                                                        remote.value().end());
        for (const auto& [key, version] :
             BucketEntries(*engine_, *ring_, self, peer, replicas_, kBuckets, bucket)) {
            const auto it = remote_versions.find(key);
            if (it != remote_versions.end() && it->second >= version) continue;
            auto record = engine_->Get(key);
            if (record.ok() && transport_->Store(peer, std::move(record.value())).ok()) ++pushed;
        }
    }
    return pushed;
}

}  // namespace dos
