#pragma once

// Pure tap-tempo types — no hardware, no Arduino, natively testable.
//
// On the tapping scarf (in tap-tempo mode):
//   tap(localMs, meshMs)     — call on every tap
//   reset()                  — call when exiting tap-tempo mode
//
// On receiving scarves:
//   setFromPacket(...)       — adopt a peer's tempo (TempoSync decides when)
//   realignTo(...)           — nudge the beat toward a same-tempo heartbeat
//
// Any scarf:
//   beatIntervalMs()         — beat period in ms; 0 = not active
//   beatPhaseMs(now)         — ms elapsed since the last beat (0 = on the beat)
//   isActive()               — true once two taps have established a tempo

#include "mesh_types.h"
#include "beat_info.h"
#include "config.h"
#include <stdint.h>
#include <cmath>

namespace Scarfnet {

struct TapTempo {
    // A tap gap longer than this resets the sequence (user stopped tapping).
    static constexpr uint32_t kMaxGapMs  = kTapMaxGapMs;
    // Rolling average window for smoothing inter-tap intervals.
    static constexpr int      kSmoothing = 8;

    // Record a tap. Gaps between taps are measured on the local clock
    // (`localMs`, millis()): mesh time is nudged by every clock-sync update,
    // and a tap sets off a burst of heartbeats, so mesh-time gaps come out
    // short while tapping. The beat is anchored in mesh time (`meshMs`, the
    // same instant) so all scarves agree where it falls. Two taps establish a
    // tempo; gaps implying a BPM outside [kTapMinBpm, kTapMaxBpm] are ignored.
    void tap(TimeMs localMs, TimeMs meshMs) {
        const uint32_t gap = localMs - _lastTapMs;
        if (_hasTapped && gap < kMaxGapMs) {
            if (_active && gap > _intervalMs * kTapRestartAfterIntervals) {
                restartAverage(meshMs);  // a pause
            } else if (_sampleCount > 0 && gap > _intervalMs * kTapDiscardAboveIntervals) {
                _lastBeatMs = meshMs;    // a stumble or missed tap: still on a beat
            } else {
                addSample((float)gap, meshMs);
            }
        } else if (_active) {
            restartAverage(meshMs);
        } else {
            // No established tempo yet — start fresh.
            _intervalMs  = 0.0f;
            _sampleCount = 0;
            _sampleHead  = 0;
            _active      = false;
        }
        _hasTapped = true;
        _lastTapMs = localMs;
    }

    // For callers whose local and mesh clocks are the same (the sim, tests).
    void tap(TimeMs now) { tap(now, now); }

    // Update beat reference from a received heartbeat.
    // `intervalMs`        — sender's beat period
    // `pktCurrentTimeMs`  — sender's mesh time at packet send
    // `pktBeatPhaseMs`    — ms into the beat the sender was at send time
    void setFromPacket(uint16_t intervalMs, TimeMs pktCurrentTimeMs, uint16_t pktBeatPhaseMs) {
        _intervalMs  = intervalMs;
        _lastBeatMs  = pktCurrentTimeMs - pktBeatPhaseMs;
        _active      = true;
        _sampleCount = 0;  // no local tap history; interval comes from the wire
        _sampleHead  = 0;
    }

    // Move the beat a fraction of the way toward a peer's, which reported
    // `pktBeatPhaseMs` into the beat at its mesh time `pktCurrentTimeMs`.
    // Takes the short way round the beat; returns the shift applied (ms,
    // positive = our beat moved later).
    TimeDiffMs realignTo(TimeMs pktCurrentTimeMs, uint16_t pktBeatPhaseMs,
                         float gain, TimeDiffMs maxStepMs) {
        if (!_active || _intervalMs <= 0.0f) return 0;
        const int32_t interval   = (int32_t)_intervalMs;
        const TimeMs  peerAnchor = pktCurrentTimeMs - pktBeatPhaseMs;
        int32_t error = timeDiff(peerAnchor, _lastBeatMs) % interval;  // (-interval, interval)
        if (error >  interval / 2) error -= interval;
        if (error < -interval / 2) error += interval;
        int32_t shift = (int32_t)std::lround(error * gain);
        if (shift >  maxStepMs) shift =  maxStepMs;
        if (shift < -maxStepMs) shift = -maxStepMs;
        _lastBeatMs = timeAdd(_lastBeatMs, shift);
        return shift;
    }

    void reset() {
        _active      = false;
        _hasTapped   = false;
        _lastTapMs   = 0;
        _lastBeatMs  = 0;
        _intervalMs  = 0.0f;
        _sampleCount = 0;
        _sampleHead  = 0;
    }

    bool     isActive()       const { return _active; }

    // Beat period in ms (rounded to nearest integer); 0 if not active.
    uint16_t beatIntervalMs() const { return _active ? (uint16_t)(_intervalMs + 0.5f) : 0; }

    // Milliseconds elapsed since the last beat at time `now`. 0 = on the beat.
    uint16_t beatPhaseMs(TimeMs now) const {
        if (!_active || _intervalMs == 0.0f) return 0;
        const int32_t interval = (int32_t)_intervalMs;
        int32_t phase = timeDiff(now, _lastBeatMs) % interval;
        return (uint16_t)(phase < 0 ? phase + interval : phase);
    }

    uint16_t beatNumber(TimeMs now) const {
        if (!_active || _intervalMs == 0.0f) return 0;
        TimeDiffMs elapsed = timeDiff(now, _lastBeatMs);
        return elapsed > 0 ? (uint16_t)(elapsed / (int32_t)_intervalMs) : 0;
    }

    // Snapshot of beat state at `now`, ready to pass to a pattern render function.
    BeatInfo beatInfo(TimeMs now) const {
        return BeatInfo{ beatIntervalMs(), beatPhaseMs(now), beatNumber(now) };
    }

private:
    void addSample(float gapMs, TimeMs meshMs) {
        if (60000.0f / gapMs < kTapMinBpm || 60000.0f / gapMs > kTapMaxBpm) return;
        // Moving average over the last kSmoothing gaps, in whole ms: the
        // interval is sent rounded, and the tapper must run the exact
        // interval its followers run.
        _samples[_sampleHead] = gapMs;
        _sampleHead = (_sampleHead + 1) % kSmoothing;
        if (_sampleCount < kSmoothing) _sampleCount++;
        float sum = 0.0f;
        for (int i = 0; i < _sampleCount; i++) sum += _samples[i];
        _intervalMs = std::round(sum / (float)_sampleCount);
        _active     = true;
        _lastBeatMs = meshMs;
    }

    // Re-anchor the beat at this tap and start a fresh average; the interval
    // is kept until the next gap replaces it.
    void restartAverage(TimeMs meshMs) {
        _lastBeatMs  = meshMs;
        _sampleCount = 0;
        _sampleHead  = 0;
    }

    bool   _active      = false;
    bool   _hasTapped   = false;       // true after the first tap; guards against t=0 false-positive
    TimeMs _lastTapMs   = 0;           // local time (millis) of the most recent tap
    TimeMs _lastBeatMs  = 0;           // mesh time of the most recent beat
    float  _intervalMs  = 0.0f;        // current beat interval (ms), averaged from _samples
    float  _samples[kSmoothing] = {};  // circular buffer of recent inter-tap intervals
    int    _sampleHead  = 0;           // next write index in _samples
    int    _sampleCount = 0;           // number of valid samples (0..kSmoothing)
};

} // namespace Scarfnet
