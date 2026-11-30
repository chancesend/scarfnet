#include <unity.h>
#include <clock_sync.h>
#include <delay_gate.h>

using namespace Scarfnet;

void test_delay_gate_first_sample_is_used()
{
    DelayGate g;
    TEST_ASSERT_TRUE(g.accept(1, -7));
}

void test_delay_gate_skips_samples_well_behind_the_best()
{
    DelayGate g;
    g.accept(1, 1);
    TEST_ASSERT_TRUE(g.accept(1, 1 - kClockDelayGateMs));       // at the edge: used
    TEST_ASSERT_FALSE(g.accept(1, 1 - kClockDelayGateMs - 1));  // delayed: skipped
}

void test_delay_gate_is_per_peer()
{
    DelayGate g;
    g.accept(1, 5);
    TEST_ASSERT_TRUE(g.accept(2, -5));  // peer 2 has no history yet
}

void test_delay_gate_forgets_old_best()
{
    DelayGate g;
    g.accept(1, 10);  // an outlier ahead...
    for (size_t i = 0; i < kClockDelayGateHistory - 1; ++i) TEST_ASSERT_FALSE(g.accept(1, 0));
    TEST_ASSERT_TRUE(g.accept(1, 0));  // ...ages out of the history
}

void test_delay_gate_forget_drops_history()
{
    DelayGate g;
    g.accept(1, 10);
    g.forget(1);
    TEST_ASSERT_TRUE(g.accept(1, 0));
}

// ─── Fleet under congestion ──────────────────────────────────────────────────
// Each heartbeat waits for a clear channel with probability `busy`, for a
// random 0–20 ms; otherwise it goes straight out. Rate discipline off, so this
// isolates what the gate does to the clock's bias.

static int32_t congestedDriftMs(bool gated, uint32_t busyPct, int rounds)
{
    const int N = 6;
    ClockSync cs[N];
    DelayGate gate[N];
    const int64_t bootUs[N] = {0, 1234000, 98765000, 4000000, 77000, 50000000};
    for (int i = 0; i < N; ++i) cs[i].rateDiscipline = false;
    uint32_t rng = 777;
    auto rnd = [&](uint32_t mod) { rng = rng * 1103515245u + 12345u; return (rng >> 8) % mod; };

    int64_t realUs = 100000000;
    auto netMs = [&](int i) { return cs[i].timeMs((TimeMs)((realUs - bootUs[i]) / 1000)); };
    int32_t start = 0;
    for (int r = 0; r < rounds; ++r) {
        if (r == 12) start = (int32_t)(netMs(0) - (TimeMs)(realUs / 1000));
        for (int from = 0; from < N; ++from) {
            realUs += 5000000 / N;
            TimeMs stamped = netMs(from);
            int64_t delayUs = kClockOneWayDelayUs + (rnd(100) < busyPct ? (int64_t)rnd(20000) : 0);
            for (int to = 0; to < N; ++to) {
                if (to == from) continue;
                int64_t atUs = realUs + delayUs - bootUs[to];
                TimeMs  nowMs = (TimeMs)(atUs / 1000);
                TimeDiffMs err = cs[to].sampleError(stamped, atUs);
                if (gated && cs[to].isWarmedUp() && !gate[to].accept((NodeId)from, err)) continue;
                cs[to].updateFromArrival(stamped, atUs, nowMs);
            }
        }
    }
    return (int32_t)(netMs(0) - (TimeMs)(realUs / 1000)) - start;
}

void test_delay_gate_holds_the_clock_under_congestion()
{
    // ~10 minutes with most heartbeats delayed.
    int32_t ungated = congestedDriftMs(false, 70, 132);
    int32_t gated   = congestedDriftMs(true, 70, 132);
    TEST_ASSERT_TRUE(ungated < -1000);  // the bias the gate exists to remove
    TEST_ASSERT_INT32_WITHIN(150, 0, gated);
}

void delay_gate_tests()
{
    RUN_TEST(test_delay_gate_first_sample_is_used);
    RUN_TEST(test_delay_gate_skips_samples_well_behind_the_best);
    RUN_TEST(test_delay_gate_is_per_peer);
    RUN_TEST(test_delay_gate_forgets_old_best);
    RUN_TEST(test_delay_gate_forget_drops_history);
    RUN_TEST(test_delay_gate_holds_the_clock_under_congestion);
}
