#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "dos/cluster/membership.h"
#include "dos/replication/transport.h"
#include "dos/ring/hash_ring.h"
#include "dos/storage/engine.h"

namespace dos {

// Summaries of the keys that both `self` and `peer` replicate, grouped into hash
// buckets. Two nodes holding the same versions produce the same digests.
std::vector<uint64_t> BucketDigests(const StorageEngine& engine, const HashRing& ring,
                                    const std::string& self, const std::string& peer, int replicas,
                                    uint32_t buckets);
KeyVersions BucketEntries(const StorageEngine& engine, const HashRing& ring,
                          const std::string& self, const std::string& peer, int replicas,
                          uint32_t buckets, uint32_t bucket);

// Periodically compares digests with each peer and pushes whatever the peer is
// missing. Each node only pushes, so two rounds (one per side) converge a pair.
class AntiEntropy {
public:
    static constexpr uint32_t kBuckets = 256;

    AntiEntropy(StorageEngine* engine, const HashRing* ring, const Membership* membership,
                ReplicaTransport* transport, int replicas)
        : engine_(engine),
          ring_(ring),
          membership_(membership),
          transport_(transport),
          replicas_(replicas) {}

    // Returns the number of objects pushed.
    size_t RunOnce();

private:
    size_t SyncWith(const std::string& peer);

    StorageEngine* const engine_;
    const HashRing* const ring_;
    const Membership* const membership_;
    ReplicaTransport* const transport_;
    const int replicas_;
};

}  // namespace dos
