#pragma once

// Skips clock samples that were delayed in transit. Hardware-free so it's
// natively testable.
//
// A heartbeat's timestamp is late by however long the sender waited for a
// clear channel. Congestion only ever adds delay, so under load the samples
// spread out on the late side while the least-delayed ones stay near the
// truth (measured: at 80% channel load the mean sample moved −4.4 ms, but the
// best of each peer's recent samples barely moved). Per peer, a sample is used
// only if it is within kClockDelayGateMs of the best of that peer's last
// kClockDelayGateHistory samples. Each sample is compared only with its
// neighbours, so corrections the clock has made since aren't double-counted.

#include "config.h"
#include "mesh_types.h"

#include <stddef.h>
#include <unordered_map>

namespace Scarfnet {

class DelayGate
{
public:
    // `errorMs`: this sample's error against our clock estimate (positive =
    // the peer reads ahead; a delayed sample reads behind). Records it, and
    // returns whether it's close enough to the peer's best to use.
    bool accept(NodeId peer, TimeDiffMs errorMs)
    {
        History& h = _peers[peer];
        h.errs[h.next] = errorMs;
        h.next = (h.next + 1) % kClockDelayGateHistory;
        if (h.count < kClockDelayGateHistory) ++h.count;

        TimeDiffMs best = errorMs;
        for (size_t i = 0; i < h.count; ++i)
            if (h.errs[i] > best) best = h.errs[i];
        return errorMs >= best - kClockDelayGateMs;
    }

    void forget(NodeId peer) { _peers.erase(peer); }

private:
    struct History {
        TimeDiffMs errs[kClockDelayGateHistory] = {};
        size_t     next  = 0;
        size_t     count = 0;
    };
    std::unordered_map<NodeId, History> _peers;
};

} // namespace Scarfnet
