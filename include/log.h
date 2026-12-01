#pragma once

#include <stdint.h>

namespace Scarfnet
{

// Lines are stamped and formatted by the caller, then queued and written to
// Serial by a low-priority task, so logging never blocks the caller on the
// UART. Before logBegin() (static constructors, early boot) lines are written
// directly. Not callable inside a portMUX critical section.
void log( const char *format , ... );

// Starts the background writer. Call once, early in setup().
void logBegin();

// Waits until queued lines are written, at most timeoutMs. Call before a
// restart so its log line isn't lost.
void logFlush( uint32_t timeoutMs );

}
