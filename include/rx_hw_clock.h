#pragma once

// When the radio actually received a packet. The ESP-NOW receive callback can
// run tens of ms after reception (measured 0–19 ms), so reading the clock
// there makes arrival times late by a varying amount. The radio stamps each
// packet on reception (rx_ctrl->timestamp: 32-bit µs, wrapping every ~71 min)
// on the same oscillator as esp_timer_get_time() but at a fixed offset. That
// offset is learned as the smallest gap seen between the two in the callback
// — the packet whose callback ran soonest after reception — over a sliding
// window. Hardware-free so it's natively testable.

#include "config.h"
#include <stdint.h>

namespace Scarfnet {

class RxHwClock
{
public:
    // nowUs: esp_timer_get_time() in the receive callback; hwUs: rx_ctrl->timestamp.
    // Returns esp_timer time at reception.
    int64_t arrivalUs(int64_t nowUs, uint32_t hwUs)
    {
        const uint32_t lag = (uint32_t)nowUs - hwUs;  // modular, so the timestamp may wrap
        observe(lag);
        const uint32_t base = _prevMin < _curMin ? _prevMin : _curMin;
        return nowUs - (int64_t)(lag - base);
    }

    // Learned gap between esp_timer and the radio timestamp, in µs.
    uint32_t baseUs() const { return _prevMin < _curMin ? _prevMin : _curMin; }

private:
    void observe(uint32_t lag)
    {
        if (lag < _curMin) _curMin = lag;
        if (++_count >= kRxHwClockWindowSamples) {
            _prevMin = _curMin;
            _curMin  = UINT32_MAX;
            _count   = 0;
        }
    }

    uint32_t _curMin  = UINT32_MAX;
    uint32_t _prevMin = UINT32_MAX;
    uint32_t _count   = 0;
};

} // namespace Scarfnet
