#pragma once

#include <stdint.h>

namespace Scarfnet {

// How long the main loop's passes take, from start to just before it blocks
// for the next frame, summarized over a reporting interval. Wall time: it
// includes time blocked inside LED sends, so it isn't CPU load.
struct LoopLoad
{
    uint32_t passes     = 0;
    uint64_t busyUs     = 0;
    uint32_t maxBusyUs  = 0;
    uint32_t overruns   = 0;   // passes that ran past the next frame's start

    void record(uint32_t passBusyUs, bool overran)
    {
        ++passes;
        busyUs += passBusyUs;
        if (passBusyUs > maxBusyUs) maxBusyUs = passBusyUs;
        if (overran) ++overruns;
    }

    uint32_t avgBusyUs() const { return passes ? (uint32_t)(busyUs / passes) : 0; }

    void reset() { *this = LoopLoad{}; }
};

// A core's load in tenths of a percent: the share of elapsedUs its idle task
// didn't run.
inline uint32_t cpuLoadPermille(uint64_t idleUs, uint64_t elapsedUs)
{
    if (elapsedUs == 0) return 0;
    if (idleUs >= elapsedUs) return 0;
    return (uint32_t)((elapsedUs - idleUs) * 1000 / elapsedUs);
}

} // namespace Scarfnet
