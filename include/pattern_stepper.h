#pragma once

// Fixed time step for patterns that build on their previous frame (fades,
// trails, per-frame random pops). They were tuned at kPatternStepMs per frame;
// rendering them faster would speed them up. Instead they advance in ticks of
// the shared clock — one render per kPatternStepMs, whatever the refresh
// rate — while the strip keeps refreshing (and dithering) in between.
// Hardware-free so it's natively testable.
//
// Ticks are aligned to network time (tick n starts at n × kPatternStepMs) and
// each render is told its tick's own time, so every scarf steps on the same
// boundaries with the same timestamps.

#include "config.h"
#include "mesh_types.h"

#include <stdint.h>

namespace Scarfnet {

class PatternStepper
{
public:
    // Calls render(tickTimeMs) once per tick that started since the last call,
    // in order. Returns whether it rendered. The first call, a jump of more
    // than kPatternMaxCatchUpTicks, or time going backward (a clock hard-set)
    // renders just the current tick.
    template <typename Render>
    bool advance(TimeMs nowMs, Render&& render)
    {
        const uint32_t tick = nowMs / kPatternStepMs;
        const int32_t  ahead = (int32_t)(tick - _lastTick);
        if (_started && ahead == 0) return false;
        if (!_started || ahead < 0 || ahead > (int32_t)kPatternMaxCatchUpTicks) {
            render((TimeMs)(tick * kPatternStepMs));
        } else {
            for (uint32_t t = _lastTick + 1; t != tick + 1; ++t)
                render((TimeMs)(t * kPatternStepMs));
        }
        _lastTick = tick;
        _started  = true;
        return true;
    }

    // Next advance() renders the current tick only (e.g. a newly selected pattern).
    void reset() { _started = false; }

private:
    uint32_t _lastTick = 0;
    bool     _started  = false;
};

} // namespace Scarfnet
