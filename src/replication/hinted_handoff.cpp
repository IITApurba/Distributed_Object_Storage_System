#include "dos/replication/hinted_handoff.h"

#include "dos/common/logging.h"

namespace dos {

size_t HintedHandoff::RunOnce() {
    size_t delivered = 0;
    for (const auto& member : membership_->Members()) {
        if (member.id == membership_->self_id() || member.state != MemberState::kAlive) continue;
        for (const auto& hint : engine_->HintsFor(member.id, 128)) {
            if (!transport_->Store(member.id, hint.record).ok()) break;
            const Status removed =
                engine_->RemoveHint(member.id, hint.record.meta.key, hint.record.meta.version);
            if (!removed.ok()) {
                DOS_LOG(kError) << "could not remove hint: " << removed.ToString();
                break;
            }
            ++delivered;
        }
    }
    if (delivered > 0) DOS_LOG(kInfo) << "handed off " << delivered << " hinted writes";
    return delivered;
}

}  // namespace dos
