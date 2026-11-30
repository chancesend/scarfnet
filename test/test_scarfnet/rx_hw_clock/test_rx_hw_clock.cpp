#include <unity.h>
#include <rx_hw_clock.h>

using Scarfnet::RxHwClock;

static const int64_t kRadioOffsetUs = 156000;  // radio clock = esp_timer - 156 ms, as measured

void test_rx_hw_clock_removes_callback_latency()
{
    // Callbacks ran 0.3–19 ms after reception (field range).
    RxHwClock hw;
    const uint32_t latencies[] = {300, 19000, 2000, 7000};
    int64_t rxUs = 10000000, arrival = 0;
    for (uint32_t lat : latencies) {
        rxUs += 1000000;
        arrival = hw.arrivalUs(rxUs + lat, (uint32_t)(rxUs - kRadioOffsetUs));
    }
    // Recovered to within the smallest latency seen.
    TEST_ASSERT_INT64_WITHIN(300, rxUs, arrival);
}

void test_rx_hw_clock_survives_timestamp_wrap()
{
    RxHwClock hw;
    const int64_t rxUs = (int64_t)UINT32_MAX + 5000000;  // the 32-bit radio timestamp has wrapped
    hw.arrivalUs(rxUs - 2000000 + 500, (uint32_t)(rxUs - 2000000 - kRadioOffsetUs));
    int64_t arrival = hw.arrivalUs(rxUs + 9000, (uint32_t)(rxUs - kRadioOffsetUs));
    TEST_ASSERT_INT64_WITHIN(500, rxUs, arrival);
}

void test_rx_hw_clock_forgets_old_minimum()
{
    // A stale minimum ages out after two windows, so a shifted offset is relearned.
    RxHwClock hw;
    int64_t rxUs = 10000000;
    hw.arrivalUs(rxUs + 100, (uint32_t)(rxUs - kRadioOffsetUs));
    for (uint32_t i = 0; i < 2 * kRxHwClockWindowSamples; ++i) {
        rxUs += 100000;
        hw.arrivalUs(rxUs + 1000, (uint32_t)(rxUs - kRadioOffsetUs - 5000));  // offset moved by 5 ms
    }
    rxUs += 100000;
    int64_t arrival = hw.arrivalUs(rxUs + 1000, (uint32_t)(rxUs - kRadioOffsetUs - 5000));
    // Every new sample had 1 ms latency, so that is the floor; the stale
    // minimum would have put arrival ~4.9 ms early.
    TEST_ASSERT_INT64_WITHIN(1, rxUs + 1000, arrival);
}

void rx_hw_clock_tests()
{
    RUN_TEST(test_rx_hw_clock_removes_callback_latency);
    RUN_TEST(test_rx_hw_clock_survives_timestamp_wrap);
    RUN_TEST(test_rx_hw_clock_forgets_old_minimum);
}
