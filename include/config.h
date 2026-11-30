#pragma once

#include <stdint.h>
#include <cstddef>

// ── Logging ──────────────────────────────────────────────────────────────────
// Per-heartbeat send/receive/clock lines. Serial output blocks the loop once
// the UART FIFO fills, so leave this off in the field.
const bool     kVerboseLogging            = false;

// ── ObservableButton ─────────────────────────────────────────────────────────
const uint32_t kButtonPollIntervalMs      = 50;
const uint32_t kButtonDebounceMs          = 10;
const uint32_t kLongPressMs               = 1000;
const uint32_t kExtraLongPressMs          = 7000;

// ── Scarf: LED output ────────────────────────────────────────────────────────
// Strip refresh period. FastLED only dithers brightness when show() runs at
// ≥ 100 fps (FL_DITHER_ENABLE_MIN_REFRESH_HZ), and dithering is what keeps
// slow, dim fades smooth between 8-bit steps; 5 ms ≈ 200 fps.
const uint32_t kLedRefreshRateMs          = 5;
const uint32_t kPaletteBlendRateMs        = 30;
const uint32_t kPaletteTransitionMs       = 2000;
const uint32_t kPatternTransitionMs       = 500;
// Patterns that build on their previous frame advance in ticks of this length
// (pattern_stepper.h), the frame period they were tuned at, so their speed
// doesn't depend on kLedRefreshRateMs. After a stall, at most this many
// missed ticks are caught up; beyond that the pattern resyncs to now.
const uint32_t kPatternStepMs             = 15;
const uint32_t kPatternMaxCatchUpTicks    = 4;
// Whole-scarf power budget (ESP32 + strip), enforced by FastLED's limiter.
// FastLED counts the MCU as fixed draw (FL_MCU_POWER_MW in platformio.ini,
// set to the ESP32's ~600 mW with the radio always listening) plus each LED's
// dark current, and dims the strip to fit the rest. Bounded by:
//   - the Atom Lite's input rating, 5 V @ 500 mA = 2.5 W, shared with the
//     strip through the Grove port;
//   - battery life, which must exceed 9 h. Worst case, strip at the cap all night:
//       hours = mAh × 3.7 V × 0.88 (5 V boost efficiency) / kBoardPowerLimitMw
//     5000 mAh: 1500 mW → 10.9 h, 1750 mW → 9.3 h, 2000 mW → 8.1 h.
//     Real patterns average below the cap, so actual life is longer.
const uint32_t kBoardPowerLimitMw         = 1500;
// The built-in LED is sent on its own, outside FastLED's frame and power
// limiter, at this brightness (see Scarf::loop).
const uint8_t  kBuiltinLedBrightness      = 30;
// Pause before restarting after the LED type changes, so the log line flushes.
const uint32_t kLedTypeRestartDelayMs     = 1000;

// ── Scarf: heartbeat ─────────────────────────────────────────────────────────
const uint32_t kHeartbeatIntervalMs       = 5000;
// Random ±jitter on each heartbeat interval, so nodes on identical schedules
// drift apart and stop colliding.
const uint32_t kHeartbeatJitterMs         = 200;
const uint32_t kMemLogIntervalMs          = 60000;
const uint32_t kSyncBlinkPeriodMs         = 5000;

// ── Scarf: burst sync after node join ────────────────────────────────────────
// Extra heartbeats sent when a node joins, so it converges pattern and clock
// quickly.
const uint32_t kBurstSyncIntervalMs       = 500;
const int      kBurstSyncCount            = 3;
// Every peer hears a join at the same moment; without jitter on the first
// burst heartbeat their bursts collide on air.
const uint32_t kBurstSyncJitterMs         = 250;

// ── Scarf: epidemic re-broadcast on accept ───────────────────────────────────
// A scarf that accepts a new state re-broadcasts it at once, so the update
// floods the network instead of trickling at the heartbeat cadence. Duplicates
// fail the sync check on arrival, so each node re-emits at most once per
// update. The random delay keeps nodes from transmitting simultaneously and
// overflowing the rx queue.
const uint32_t kRebroadcastJitterMs       = 250;

// ── Scarf: unknown-pattern alarm ─────────────────────────────────────────────
// Built-in LED flashes red when a peer names a pattern this firmware doesn't
// have. Retriggers on every such packet, so a stuck scarf keeps flashing.
const uint32_t kUnknownPatternFlashCount        = 4;
const uint32_t kUnknownPatternFlashHalfPeriodMs = 80;

// ── Tap-tempo ────────────────────────────────────────────────────────────────
// true  → long press toggles tap-tempo mode (short press feeds the beat).
// false → long press keeps the pattern with a new randomizer.
const bool     kTapTempoOnLongPress       = true;
const float    kTapMinBpm                 = 30.0f;
const float    kTapMaxBpm                 = 300.0f;
// A longer gap between taps starts a new tap sequence.
const uint32_t kTapMaxGapMs               = 3000;
// With a tempo running, a gap longer than this many beats is a stumble or a
// missed tap: it re-anchors the beat but stays out of the average.
const float    kTapDiscardAboveIntervals  = 1.5f;
// A gap longer than this many beats is a pause: the beat re-anchors and the
// average starts over, so the next gap sets the tempo (how to slow down a lot).
const float    kTapRestartAfterIntervals  = 2.5f;
// Followers nudge their beat toward each same-tempo heartbeat by this fraction
// of the phase error, at most kBeatRealignMaxStepMs per heartbeat, so one
// late packet can't yank the beat.
const float    kBeatRealignGain           = 0.2f;
const int32_t  kBeatRealignMaxStepMs      = 20;
// Realignments at least this large are always logged; smaller ones only with
// kVerboseLogging.
const int32_t  kBeatRealignLogMs          = 5;

// ── ESP-NOW ──────────────────────────────────────────────────────────────────
// All scarves must share a channel. 6 avoids overlap with 1 and 11.
const uint8_t  kEspNowChannel             = 6;
// esp_now_init() failure is unrecoverable in place: wait, then restart.
const uint32_t kEspNowInitFailRestartMs   = 1000;

// ── ScarfNet identity ────────────────────────────────────────────────────────
// Logical network ID stamped on every heartbeat; packets with another ID are
// dropped. "SCRN" in ASCII.
const uint32_t kDefaultScarfNetId         = 0x5343524E;

// ── Mesh: node tracking ──────────────────────────────────────────────────────
// Tolerates two missed heartbeats before a peer counts as gone.
const uint32_t kNodeTimeoutMs             = 3 * kHeartbeatIntervalMs;

// ── Clock sync ───────────────────────────────────────────────────────────────
// The first samples hard-set the offset: a fresh boot is hours away from the
// network clock, too far to track.
const int      kClockWarmupSamples        = 3;

// After warmup, a sample further than this from our estimate is from another
// clock domain: jump to it if ahead, ignore it if behind (see clock_sync.h).
const int32_t  kClockMaxDeviationMs       = 5000;

// Time from a heartbeat being stamped to our receive callback, which stamps
// arrival. A timestamp is this old on arrival; uncompensated, every received
// packet pulls the network clock back by alpha × the delay and the fleet's
// shared clock runs slow (measured: −0.157% with 6 scarves). Measured at the
// desk with 7 scarves: ~2.6 ms on average, but the delay gate keeps only the
// least-delayed samples, which arrive ~0.8 ms sooner. Congestion adds to the
// delay; the gate and rate discipline absorb it. (The radio's own receive
// timestamp, rx_ctrl->timestamp, was tried and read up to 77 ms off.)
const int64_t  kClockOneWayDelayUs        = 1800;

// Delay gate (delay_gate.h): a sample is used only if within this many ms of
// the best of the sender's last kClockDelayGateHistory samples. Chosen from a
// stress run: keeps ~80% of samples on a quiet channel and ~35% at 80% load,
// cutting the congestion bias from −4.4 ms to −0.9 ms.
const size_t   kClockDelayGateHistory     = 8;
const int32_t  kClockDelayGateMs          = 2;

// Rate discipline on/off (ClockSync::rateDiscipline defaults to this).
const bool     kClockRateDiscipline       = true;
// Log each heartbeat's clock-sample error ([SYNC][ERR]), for bench validation.
const bool     kLogClockSamples           = false;

// Rate discipline (clock_sync.h): over each window, measure how fast the
// network clock runs against this scarf's crystal. Beyond the deadband — wider
// than crystal spread (±20 ppm between scarves) — move the rate correction by
// gain × the measured drift, up to the max.
const uint32_t kClockRateWindowMs         = 120000;
const float    kClockRateDeadbandPpm      = 150.0f;  // 2-min windows swing ±150 ppm on noise alone
const float    kClockRateGain             = 0.5f;
const float    kClockRateMaxPpm           = 5000.0f;

// Weight of each new in-range sample in the offset estimate.
const float    kClockEmaAlpha             = 0.4f;

// In-range corrections are slewed: the synced clock runs at most this fraction
// faster or slower than real time until it reaches the target, so it never
// runs backward.
const float    kClockSlewRate             = 0.5f;

// ── OTA ──────────────────────────────────────────────────────────────────────
const uint32_t kOtaHoldMs                 = 5000;
const uint32_t kOtaBootBlinkHalfPeriodMs  = 200;
const uint32_t kOtaIdleBlinkHalfPeriodMs  = 500;
const uint32_t kOtaConnectLedHalfPeriodMs = 150;
const uint32_t kOtaScanIntervalMs         = 3000;
const uint32_t kOtaConnectTimeoutMs       = 15000;
const uint32_t kOtaConnectPollMs          = 10;
const size_t   kOtaFlashChunkBytes        = 4096;  // one flash sector
// Server gives up on one receiver's download after this long, so a stalled
// client can't block every other scarf waiting to update.
const uint32_t kOtaServeTimeoutMs         = 60000;
// The server streams to one receiver at a time, so a receiver may wait for
// another's download; waiting beats timing out and losing its turn.
const uint32_t kOtaHttpTimeoutMs          = kOtaServeTimeoutMs + 5000;
static_assert(kOtaHttpTimeoutMs > kOtaServeTimeoutMs, "a queued receiver must outwait one download");
static_assert(kOtaHttpTimeoutMs <= UINT16_MAX, "HTTPClient::setTimeout takes uint16_t ms");
const uint32_t kOtaStreamReadTimeoutMs    = 10000;

// Receiver LED feedback.
const int      kOtaServerFoundStrobeCount        = 3;
const uint32_t kOtaServerFoundStrobeHalfPeriodMs = 80;
const int      kOtaInfoVerifiedStrobeCount        = 4;
const uint32_t kOtaInfoVerifiedStrobeHalfPeriodMs = 60;
// Download progress pulse speeds up from the first to the second half-period.
const uint32_t kOtaProgressPulseStartHalfPeriodMs = 1000;
const uint32_t kOtaProgressPulseEndHalfPeriodMs   = 50;
const uint32_t kOtaSuccessDisplayMs       = 2000;
// Pause before an OTA restart, so the log line flushes.
const uint32_t kOtaRestartFlushMs         = 100;

// ── OTA: automatic update ────────────────────────────────────────────────────
// Once a peer on newer firmware has been seen, scan the ESP-NOW channel in the
// background for an OTA server AP (it shares the channel, so the radio never
// leaves the mesh). A newer server restarts this scarf into receiver mode,
// which restarts back to normal if no update completes in time.
const uint32_t kOtaAutoScanIntervalMs     = 10000;
const uint32_t kOtaAutoScanDwellMs        = 150;
const uint32_t kOtaAutoTimeoutMs          = 120000;
// Backoff after failed automatic attempts, measured from boot (see ota_auto.h).
const uint32_t kOtaAutoBackoffBaseMs      = 30000;
const uint32_t kOtaAutoBackoffStepMs      = 15000;
const uint32_t kOtaAutoBackoffMaxMs       = 240000;
