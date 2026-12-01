#pragma once

// What the built-in status LED shows, as a pure function of scarf state.
// Hardware-free so the indicator priorities and timings are natively testable.
//
// Priority (highest first):
//   1. Unknown-pattern alarm — rapid red flashes (FlashBurst)
//   2. Local pattern change  — one brief white flash
//   3. Tap-tempo mode        — dim green glow, brighter green flash on each beat
//   4. Sync blink            — brief flash on a shared mesh-time period;
//                              blue normally, red if a peer runs newer firmware

#include "config.h"
#include "defines.h"
#include "mesh_types.h"
#include <stdint.h>

namespace Scarfnet {

// A fixed-length burst of on/off flashes. Retriggering restarts it. Times are
// whatever monotonic clock the caller uses (local millis(), so a mesh clock
// jump can't stretch or cut the burst short).
class FlashBurst
{
public:
    FlashBurst(uint32_t count, uint32_t halfPeriodMs)
        : _durationMs(count * 2 * halfPeriodMs), _halfPeriodMs(halfPeriodMs) {}

    void trigger(uint32_t now) { _startMs = now; _active = true; }

    bool isActive(uint32_t now)
    {
        if (_active && now - _startMs >= _durationMs) _active = false;
        return _active;
    }

    // True during the "on" half of each flash.
    bool isOn(uint32_t now)
    {
        return isActive(now) && ((now - _startMs) / _halfPeriodMs) % 2 == 0;
    }

private:
    uint32_t _durationMs;
    uint32_t _halfPeriodMs;
    uint32_t _startMs {0};
    bool     _active  {false};
};

struct IndicatorState {
    bool     alarmActive;       // FlashBurst::isActive()
    bool     alarmOn;           // FlashBurst::isOn()
    bool     pressFlashOn;      // FlashBurst::isOn() for a local pattern change
    bool     tapTempoMode;
    bool     tempoActive;       // TapTempo::isActive()
    uint16_t beatIntervalMs;    // TapTempo::beatIntervalMs()
    uint16_t beatPhaseMs;       // TapTempo::beatPhaseMs(now)
    TimeMs   meshTimeMs;
    bool     newerVersionSeen;
};

static const CRGB kAlarmColor          (kIndicatorLevel, 0, 0);
static const CRGB kSyncBlinkColor      (0, 0, kIndicatorLevel);
static const CRGB kSyncBlinkNewerColor (kIndicatorLevel, 0, 0);  // a peer runs newer firmware
static const CRGB kPressFlashColor     (kPatternPressFlashLevel, kPatternPressFlashLevel, kPatternPressFlashLevel);
static const CRGB kTapBeatColor        (0, kTapBeatLevel, 0);
static const CRGB kTapModeIdleColor    (0, kTapModeIdleLevel, 0);

inline CRGB builtinLedColor(const IndicatorState& s)
{
    if (s.alarmActive)
        return s.alarmOn ? kAlarmColor : CRGB::Black;

    if (s.pressFlashOn)
        return kPressFlashColor;

    if (s.tapTempoMode) {
        // Bright green pulse at the beat rate confirms tempo lock.
        if (s.tempoActive && s.beatIntervalMs > 0 &&
            (uint32_t)s.beatPhaseMs * 100 < (uint32_t)s.beatIntervalMs * kTapBeatPulseDutyPercent)
            return kTapBeatColor;
        return kTapModeIdleColor;  // dim glow: tap-tempo mode is on
    }

    // Sync blink on a shared period so all scarves pulse together.
    if ((s.meshTimeMs % kSyncBlinkPeriodMs) * 100 < kSyncBlinkPeriodMs * kSyncBlinkDutyPercent)
        return s.newerVersionSeen ? kSyncBlinkNewerColor : kSyncBlinkColor;
    return CRGB::Black;
}

} // namespace Scarfnet
