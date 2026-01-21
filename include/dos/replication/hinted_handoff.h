#pragma once

#include <cstddef>

#include "dos/cluster/membership.h"
#include "dos/replication/transport.h"
#include "dos/storage/engine.h"

namespace dos {

// Delivers writes that were held back while their replica was unreachable.
class HintedHandoff {
public:
    HintedHandoff(StorageEngine* engine, const Membership* membership, ReplicaTransport* transport)
        : engine_(engine), membership_(membership), transport_(transport) {}

    // Returns the number of hints delivered.
    size_t RunOnce();

private:
    StorageEngine* const engine_;
    const Membership* const membership_;
    ReplicaTransport* const transport_;
};

}  // namespace dos
