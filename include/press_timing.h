#pragma once

// When a debounced press happened. The button is polled, so the poll that
// notices a press can be up to a poll interval after the finger went down; an
// interrupt on the pin catches the actual edge. The poll still decides whether
// there was a press at all: GPIO36/39 can raise spurious interrupts while
// Wi-Fi is active (ESP32 errata), so an edge is only trusted when it falls
// between the previous poll and the one that saw the press. Hardware-free so
// it's natively testable.

#include <stdint.h>

namespace Scarfnet {

inline uint32_t pressTimeMs(bool haveEdge, uint32_t edgeMs, uint32_t prevPollMs, uint32_t pollMs)
{
    if (!haveEdge) return pollMs;
    const uint32_t sinceEdge = pollMs - edgeMs;  // wraps huge if the edge is after the poll
    const uint32_t window    = pollMs - prevPollMs;
    return sinceEdge <= window ? edgeMs : pollMs;
}

} // namespace Scarfnet
