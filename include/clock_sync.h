#pragma once

// Network clock estimate from peers' heartbeat timestamps. Hardware-free so it
// is natively testable.
//
// `offset` is the target: the best estimate of network time minus millis().
// timeMs() applies a displayed offset that slews toward the target at up to
// kClockSlewRate, so small corrections play out as a brief speed-up or
// slow-down of the animation rather than a visible skip, and the synced clock
// never runs backward. Hard-sets (warmup, jump to an ahead domain) take effect
// at once.
//
// A heartbeat's timestamp is late on arrival. updateFromArrival() compensates
// the typical delay (kClockOneWayDelayUs), and Mesh skips samples delayed
// further by channel congestion (delay_gate.h). Rate discipline is the
// backstop for any bias left: crystals are far more accurate (±20 ppm) than
// the drift a biased sample stream causes, so each scarf measures how fast the
// network clock runs against its own crystal over a window and, when it's off
// by more than crystal spread could explain, adds time back at a steady rate.

#include <stdint.h>
#include <cmath>
#include <cstdlib>

#include "config.h"
#include "mesh_types.h"

namespace Scarfnet {

struct ClockSync {
    TimeDiffMs offset         = 0;     // target: millis() + offset == network time
    int        samples        = 0;     // heartbeats processed so far
    float      rateCorrection = 0.0f;  // network ms added per local ms (rate discipline)
    bool       rateDiscipline = true;   // tests turn it off to isolate other mechanisms

    enum class Action { Warmup, Track, JumpAhead, IgnoreBehind };

    // Feed one peer timestamp. localMs is millis() at the instant the peer
    // stamped it; nowMs is millis() now (defaults to the same instant).
    // Returns what was done with the sample.
    Action update(TimeMs peerTimeMs, TimeMs localMs) { return update(peerTimeMs, localMs, localMs); }
    Action update(TimeMs peerTimeMs, TimeMs localMs, TimeMs nowMs) {
        TimeDiffMs rawDelta = timeDiff(peerTimeMs, localMs);

        if (samples < kClockWarmupSamples) {
            hardSet(rawDelta, nowMs);
            ++samples;
            return Action::Warmup;
        }

        // A sample far from our estimate is from a different clock domain —
        // e.g. a group of scarves that rebooted together and warmed up on each
        // other. The domain that is AHEAD wins: jump to a far-ahead sender,
        // ignore a far-behind one (it will jump to ours). Every group converges
        // on the furthest-ahead clock with no voting. We stay warmed up after a
        // jump so a behind-domain peer heard next can't drag us back. Packets
        // are CRC-checked, so a corrupt far-future timestamp is not a concern.
        TimeDiffMs diff = offsetDiff(rawDelta, offset);
        if (diff > kClockMaxDeviationMs) {
            hardSet(rawDelta, nowMs);
            return Action::JumpAhead;
        }
        if (diff < -kClockMaxDeviationMs)
            return Action::IgnoreBehind;

        rebaseSlew(nowMs);
        if (rateDiscipline) offset = offsetAdd(offset, rateSince(nowMs));
        offset = offsetAdd(offset, (TimeDiffMs)lroundf(kClockEmaAlpha * (float)diff));
        if (rateDiscipline) disciplineRate(nowMs);
        return Action::Track;
    }

    // Feed a heartbeat by its arrival: `arrivalLocalUs` is the microsecond
    // timer millis() is derived from, read when the packet arrived.
    Action updateFromArrival(TimeMs peerTimeMs, int64_t arrivalLocalUs, TimeMs nowMs) {
        return update(peerTimeMs, localMsAtSend(arrivalLocalUs), nowMs);
    }

    // A heartbeat's error against our current estimate: positive means the
    // sender reads ahead of us. What the delay gate (delay_gate.h) judges.
    TimeDiffMs sampleError(TimeMs peerTimeMs, int64_t arrivalLocalUs) const {
        return offsetDiff(timeDiff(peerTimeMs, localMsAtSend(arrivalLocalUs)), offset);
    }

    // millis() at the instant the sender stamped a packet that arrived at
    // `arrivalLocalUs`, kClockOneWayDelayUs earlier.
    static TimeMs localMsAtSend(int64_t arrivalLocalUs) {
        return (TimeMs)((arrivalLocalUs - kClockOneWayDelayUs) / 1000);
    }

    // Offset actually applied at localMs: slewing from where it was at the last
    // update toward the target at kClockSlewRate ms per ms.
    TimeDiffMs displayedOffset(TimeMs localMs) const {
        if (timeDiff(localMs, _slewFromMs) < 0) return _slewFromOffset;  // before the slew began
        TimeDiffMs gap     = offsetDiff(offset, _slewFromOffset);
        float      maxStep = kClockSlewRate * (float)(localMs - _slewFromMs);
        if (maxStep >= (float)std::abs(gap)) return offset;
        TimeDiffMs step = (TimeDiffMs)maxStep;  // floor: |step| < |gap|, so no overshoot
        return offsetAdd(_slewFromOffset, gap > 0 ? step : -step);
    }

    TimeMs timeMs(TimeMs localMs) const {
        return timeAdd(localMs, displayedOffset(localMs));
    }

    bool isWarmedUp() const { return samples >= kClockWarmupSamples; }

private:
    void hardSet(TimeDiffMs newOffset, TimeMs nowMs) {
        offset          = newOffset;
        _slewFromOffset = newOffset;
        _slewFromMs     = nowMs;
        // A jump isn't drift: start the rate measurement over from here.
        _rateAppliedMs  = nowMs;
        _rateCarry      = 0.0f;
        _rateWindowMs   = nowMs;
        _rateWindowOffset = newOffset;
    }

    // Freeze the displayed offset as the new slew start before moving the target.
    void rebaseSlew(TimeMs nowMs) {
        _slewFromOffset = displayedOffset(nowMs);
        _slewFromMs     = nowMs;
    }

    // Whole ms of rate correction accrued since it was last applied.
    TimeDiffMs rateSince(TimeMs nowMs) {
        float accrued = rateCorrection * (float)timeDiff(nowMs, _rateAppliedMs) + _rateCarry;
        TimeDiffMs whole = (TimeDiffMs)accrued;
        _rateCarry     = accrued - (float)whole;
        _rateAppliedMs = nowMs;
        return whole;
    }

    // Once per window: how fast has the network clock run against our crystal?
    // Beyond crystal spread, move the correction part of the way to cancel it.
    void disciplineRate(TimeMs nowMs) {
        TimeDiffMs elapsed = timeDiff(nowMs, _rateWindowMs);
        if (elapsed < (TimeDiffMs)kClockRateWindowMs) return;
        float drift = (float)offsetDiff(offset, _rateWindowOffset) / (float)elapsed;
        if (std::fabs(drift) > kClockRateDeadbandPpm * 1e-6f) {
            const float maxCorrection = kClockRateMaxPpm * 1e-6f;
            rateCorrection -= kClockRateGain * drift;
            if (rateCorrection >  maxCorrection) rateCorrection =  maxCorrection;
            if (rateCorrection < -maxCorrection) rateCorrection = -maxCorrection;
        }
        _rateWindowMs     = nowMs;
        _rateWindowOffset = offset;
    }

    TimeDiffMs _slewFromOffset   = 0;
    TimeMs     _slewFromMs       = 0;
    TimeMs     _rateAppliedMs    = 0;
    float      _rateCarry        = 0.0f;
    TimeMs     _rateWindowMs     = 0;
    TimeDiffMs _rateWindowOffset = 0;
};

} // namespace Scarfnet
