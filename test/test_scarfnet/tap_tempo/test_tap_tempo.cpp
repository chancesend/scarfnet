#include <unity.h>
#include <tap_tempo.h>

using Scarfnet::TapTempo;
using Scarfnet::TimeMs;

// ─── Initial state ───────────────────────────────────────────────────────────

void test_tap_tempo_initial_not_active() {
    TapTempo tt;
    TEST_ASSERT_FALSE(tt.isActive());
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatIntervalMs());
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatPhaseMs(1000));
}

// ─── Activation ──────────────────────────────────────────────────────────────

void test_tap_tempo_single_tap_not_active() {
    TapTempo tt;
    tt.tap(1000);
    TEST_ASSERT_FALSE(tt.isActive());
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatIntervalMs());
}

void test_tap_tempo_two_taps_becomes_active() {
    TapTempo tt;
    tt.tap(0);
    tt.tap(500);
    TEST_ASSERT_TRUE(tt.isActive());
}

void test_tap_tempo_two_taps_interval_correct() {
    TapTempo tt;
    tt.tap(0);
    tt.tap(500);
    TEST_ASSERT_EQUAL_UINT16(500, tt.beatIntervalMs());
}

// ─── Gap reset / re-anchor ───────────────────────────────────────────────────

void test_tap_tempo_large_gap_no_tempo_resets() {
    // No established tempo: large gap on second tap → stays inactive.
    TapTempo tt;
    tt.tap(0);
    tt.tap(TapTempo::kMaxGapMs + 1);  // gap too large, no tempo yet
    TEST_ASSERT_FALSE(tt.isActive());
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatIntervalMs());
}

void test_tap_tempo_large_gap_reanchors_if_active() {
    // Established tempo: large gap re-anchors the phase but stays active.
    TapTempo tt;
    tt.tap(0);
    tt.tap(500);  // active, interval=500
    TEST_ASSERT_TRUE(tt.isActive());
    TimeMs reanchorNow = 500 + TapTempo::kMaxGapMs + 1;
    tt.tap(reanchorNow);
    TEST_ASSERT_TRUE(tt.isActive());
    TEST_ASSERT_EQUAL_UINT16(500, tt.beatIntervalMs());
    // Phase should be 0 immediately after the re-anchor tap.
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatPhaseMs(reanchorNow));
}

void test_tap_tempo_tap_exactly_at_max_gap_resets() {
    TapTempo tt;
    tt.tap(0);
    tt.tap(TapTempo::kMaxGapMs);  // exactly at limit — should reset (< not <=)
    TEST_ASSERT_FALSE(tt.isActive());
}

void test_tap_tempo_tap_just_under_max_gap_keeps_active() {
    TapTempo tt;
    // 1000ms = 60 BPM — well within valid range and under kMaxGapMs
    tt.tap(0);
    tt.tap(1000);
    TEST_ASSERT_TRUE(tt.isActive());
}

// ─── BPM range filter ────────────────────────────────────────────────────────

void test_tap_tempo_rejects_too_slow_tap() {
    // 2500ms interval = 24 BPM, below kTapMinBpm (30). Should not become active.
    TapTempo tt;
    tt.tap(0);
    tt.tap(2500);
    TEST_ASSERT_FALSE(tt.isActive());
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatIntervalMs());
}

void test_tap_tempo_rejects_too_fast_tap() {
    // 100ms interval = 600 BPM, above kTapMaxBpm (240). Should not become active.
    TapTempo tt;
    tt.tap(0);
    tt.tap(100);
    TEST_ASSERT_FALSE(tt.isActive());
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatIntervalMs());
}

void test_tap_tempo_accepts_min_bpm_boundary() {
    // 2000ms = exactly 30 BPM (kTapMinBpm). Should become active.
    TapTempo tt;
    tt.tap(0);
    tt.tap(2000);
    TEST_ASSERT_TRUE(tt.isActive());
}

void test_tap_tempo_accepts_max_bpm_boundary() {
    // 250ms = exactly 240 BPM (kTapMaxBpm). Should become active.
    TapTempo tt;
    tt.tap(0);
    tt.tap(250);
    TEST_ASSERT_TRUE(tt.isActive());
}

void test_tap_tempo_invalid_tap_does_not_reset_active_tempo() {
    // Establish a tempo, then tap out-of-range. Tempo should be preserved.
    TapTempo tt;
    tt.tap(0);
    tt.tap(500);  // 120 BPM, active
    TEST_ASSERT_TRUE(tt.isActive());
    tt.tap(600);  // 100ms later = 600 BPM, too fast — ignored
    TEST_ASSERT_TRUE(tt.isActive());
    TEST_ASSERT_UINT16_WITHIN(5, 500, tt.beatIntervalMs());
}

// ─── Local clock for intervals, mesh time for the beat ───────────────────────

void test_tap_tempo_interval_ignores_mesh_clock_corrections() {
    // Field capture: taps 502 ms apart on the local clock, while clock sync
    // pulled mesh time back ~9 ms per tap. The tempo must come from the
    // local gaps.
    TapTempo tt;
    TimeMs local = 10000, mesh = 50000;
    for (int i = 0; i < 9; ++i) {
        tt.tap(local, mesh);
        local += 502;
        mesh  += 502 - 9;
    }
    TEST_ASSERT_EQUAL_UINT16(502, tt.beatIntervalMs());
}

void test_tap_tempo_beat_anchors_at_mesh_time_of_tap() {
    TapTempo tt;
    tt.tap(1000, 70000);
    tt.tap(1500, 70480);
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatPhaseMs(70480));
    TEST_ASSERT_EQUAL_UINT16(100, tt.beatPhaseMs(70580));
}

// ─── Skipped beats and pauses ────────────────────────────────────────────────

static void steadyTaps(TapTempo& tt, TimeMs& t, int count, uint32_t intervalMs)
{
    for (int i = 0; i < count; ++i) { tt.tap(t); t += intervalMs; }
    t -= intervalMs;  // t = time of the last tap
}

void test_tap_tempo_discards_skipped_beat_but_keeps_phase() {
    TapTempo tt;
    TimeMs t = 0;
    steadyTaps(tt, t, 9, 500);
    t += 950;  // 1.9 beats: a missed tap
    tt.tap(t);
    TEST_ASSERT_EQUAL_UINT16(500, tt.beatIntervalMs());
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatPhaseMs(t));  // still on this tap's beat
}

void test_tap_tempo_keeps_gap_at_discard_threshold() {
    TapTempo tt;
    TimeMs t = 0;
    steadyTaps(tt, t, 2, 500);
    t += (uint32_t)(500 * kTapDiscardAboveIntervals);  // exactly 1.5 beats: kept
    tt.tap(t);
    TEST_ASSERT_EQUAL_UINT16(625, tt.beatIntervalMs());
}

void test_tap_tempo_pause_restarts_the_average() {
    TapTempo tt;
    TimeMs t = 0;
    steadyTaps(tt, t, 9, 500);
    t += (uint32_t)(500 * kTapRestartAfterIntervals) + 1;  // > 2 beats: a pause
    tt.tap(t);
    TEST_ASSERT_EQUAL_UINT16(500, tt.beatIntervalMs());  // tempo kept...
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatPhaseMs(t));      // ...beat re-anchored
    t += 857;  // then a much slower tempo is taken at once, not discarded
    tt.tap(t);
    TEST_ASSERT_EQUAL_UINT16(857, tt.beatIntervalMs());
}

void test_tap_tempo_recorded_session_with_missed_beats() {
    // Local inter-tap gaps from a field capture tapping to a 120 BPM
    // metronome, including one missed beat (948) and a longer pause (1974).
    static const uint16_t gaps[] = {
        527, 501, 511, 528, 510, 479, 466, 522, 541, 488, 479, 527, 477, 501, 519, 480,
        523, 526, 948, 520, 482, 497, 495, 511, 511, 489, 492, 507, 512, 515, 502, 483,
        484, 490, 524, 504, 480, 513, 516, 483, 496, 509, 1974, 536, 487, 503, 483, 504,
        512, 476, 517, 515, 489, 499, 493, 485, 503, 512, 508, 503, 499, 507, 484};
    TapTempo tt;
    TimeMs t = 1000;
    tt.tap(t);
    for (size_t i = 0; i < sizeof(gaps) / sizeof(gaps[0]); ++i) {
        t += gaps[i];
        tt.tap(t);
        if (i >= 8) TEST_ASSERT_UINT16_WITHIN(45, 502, tt.beatIntervalMs());  // was 554 and 677 before
    }
    TEST_ASSERT_UINT16_WITHIN(8, 502, tt.beatIntervalMs());
}

// ─── Smoothing ───────────────────────────────────────────────────────────────

void test_tap_tempo_smoothing_converges() {
    TapTempo tt;
    // Tap at 500ms intervals several times. Interval should stay at 500.
    for (int i = 0; i <= 8; ++i)
        tt.tap(i * 500);
    TEST_ASSERT_TRUE(tt.isActive());
    // After many consistent taps, smoothed interval should be very close to 500.
    TEST_ASSERT_UINT16_WITHIN(5, 500, tt.beatIntervalMs());
}

// ─── Beat phase ──────────────────────────────────────────────────────────────

void test_tap_tempo_beat_phase_zero_immediately_after_tap() {
    TapTempo tt;
    tt.tap(0);
    tt.tap(500);
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatPhaseMs(500));
}

void test_tap_tempo_beat_phase_progresses() {
    TapTempo tt;
    tt.tap(0);
    tt.tap(500);
    // 100ms after last tap = 100ms into the 500ms beat
    TEST_ASSERT_EQUAL_UINT16(100, tt.beatPhaseMs(600));
}

void test_tap_tempo_beat_phase_wraps_at_interval() {
    TapTempo tt;
    tt.tap(0);
    tt.tap(500);
    // 600ms after last tap = 100ms into next beat (600 % 500 = 100)
    TEST_ASSERT_EQUAL_UINT16(100, tt.beatPhaseMs(1100));
}

// ─── reset() ─────────────────────────────────────────────────────────────────

void test_tap_tempo_reset_clears_state() {
    TapTempo tt;
    tt.tap(0);
    tt.tap(500);
    TEST_ASSERT_TRUE(tt.isActive());
    tt.reset();
    TEST_ASSERT_FALSE(tt.isActive());
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatIntervalMs());
    TEST_ASSERT_EQUAL_UINT16(0, tt.beatPhaseMs(1000));
}

// ─── setFromPacket() ─────────────────────────────────────────────────────────

void test_tap_tempo_set_from_packet_becomes_active() {
    TapTempo tt;
    tt.setFromPacket(500, 10000, 100);
    TEST_ASSERT_TRUE(tt.isActive());
    TEST_ASSERT_EQUAL_UINT16(500, tt.beatIntervalMs());
}

void test_tap_tempo_set_from_packet_phase_correct() {
    TapTempo tt;
    // Packet says: at t=10000, we were 100ms into a 500ms beat.
    // Last beat was at 10000 - 100 = 9900.
    tt.setFromPacket(500, 10000, 100);
    // At t=10200, elapsed since last beat = 10200 - 9900 = 300
    TEST_ASSERT_EQUAL_UINT16(300, tt.beatPhaseMs(10200));
}

void test_tap_tempo_set_from_packet_phase_wraps() {
    TapTempo tt;
    // Last beat at 9900 (= 10000 - 100), interval 500.
    tt.setFromPacket(500, 10000, 100);
    // At t=10500: elapsed = 10500 - 9900 = 600; 600 % 500 = 100
    TEST_ASSERT_EQUAL_UINT16(100, tt.beatPhaseMs(10500));
}

// ---------------------------------------------------------------------------

void tap_tempo_tests() {
    RUN_TEST(test_tap_tempo_initial_not_active);
    RUN_TEST(test_tap_tempo_single_tap_not_active);
    RUN_TEST(test_tap_tempo_two_taps_becomes_active);
    RUN_TEST(test_tap_tempo_two_taps_interval_correct);
    RUN_TEST(test_tap_tempo_large_gap_no_tempo_resets);
    RUN_TEST(test_tap_tempo_large_gap_reanchors_if_active);
    RUN_TEST(test_tap_tempo_tap_exactly_at_max_gap_resets);
    RUN_TEST(test_tap_tempo_tap_just_under_max_gap_keeps_active);
    RUN_TEST(test_tap_tempo_rejects_too_slow_tap);
    RUN_TEST(test_tap_tempo_rejects_too_fast_tap);
    RUN_TEST(test_tap_tempo_accepts_min_bpm_boundary);
    RUN_TEST(test_tap_tempo_accepts_max_bpm_boundary);
    RUN_TEST(test_tap_tempo_invalid_tap_does_not_reset_active_tempo);
    RUN_TEST(test_tap_tempo_interval_ignores_mesh_clock_corrections);
    RUN_TEST(test_tap_tempo_beat_anchors_at_mesh_time_of_tap);
    RUN_TEST(test_tap_tempo_discards_skipped_beat_but_keeps_phase);
    RUN_TEST(test_tap_tempo_keeps_gap_at_discard_threshold);
    RUN_TEST(test_tap_tempo_pause_restarts_the_average);
    RUN_TEST(test_tap_tempo_recorded_session_with_missed_beats);
    RUN_TEST(test_tap_tempo_smoothing_converges);
    RUN_TEST(test_tap_tempo_beat_phase_zero_immediately_after_tap);
    RUN_TEST(test_tap_tempo_beat_phase_progresses);
    RUN_TEST(test_tap_tempo_beat_phase_wraps_at_interval);
    RUN_TEST(test_tap_tempo_reset_clears_state);
    RUN_TEST(test_tap_tempo_set_from_packet_becomes_active);
    RUN_TEST(test_tap_tempo_set_from_packet_phase_correct);
    RUN_TEST(test_tap_tempo_set_from_packet_phase_wraps);
}
