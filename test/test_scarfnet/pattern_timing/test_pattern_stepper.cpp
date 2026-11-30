#include <unity.h>
#include <pattern_stepper.h>

#include <vector>

using namespace Scarfnet;

struct Recorder {
    std::vector<TimeMs> ticks;
    bool advance(PatternStepper& s, TimeMs now) { return s.advance(now, [&](TimeMs t) { ticks.push_back(t); }); }
};

void test_pattern_stepper_first_call_renders_current_tick()
{
    PatternStepper s; Recorder r;
    TEST_ASSERT_TRUE(r.advance(s, 1000 + 7));
    TEST_ASSERT_EQUAL_size_t(1, r.ticks.size());
    TEST_ASSERT_EQUAL_UINT32(1000 + 7 - (1000 + 7) % kPatternStepMs, r.ticks[0]);
}

void test_pattern_stepper_same_tick_does_not_render()
{
    PatternStepper s; Recorder r;
    const TimeMs t0 = 100 * kPatternStepMs;
    r.advance(s, t0);
    TEST_ASSERT_FALSE(r.advance(s, t0 + kPatternStepMs - 1));
    TEST_ASSERT_EQUAL_size_t(1, r.ticks.size());
}

void test_pattern_stepper_renders_each_missed_tick_in_order()
{
    PatternStepper s; Recorder r;
    const TimeMs t0 = 100 * kPatternStepMs;
    r.advance(s, t0);
    r.advance(s, t0 + 3 * kPatternStepMs + 2);
    TEST_ASSERT_EQUAL_size_t(4, r.ticks.size());
    for (int i = 1; i <= 3; ++i) TEST_ASSERT_EQUAL_UINT32(t0 + i * kPatternStepMs, r.ticks[i]);
}

void test_pattern_stepper_long_stall_resyncs()
{
    PatternStepper s; Recorder r;
    const TimeMs t0 = 100 * kPatternStepMs;
    r.advance(s, t0);
    r.advance(s, t0 + (kPatternMaxCatchUpTicks + 1) * kPatternStepMs);
    TEST_ASSERT_EQUAL_size_t(2, r.ticks.size());
    TEST_ASSERT_EQUAL_UINT32(t0 + (kPatternMaxCatchUpTicks + 1) * kPatternStepMs, r.ticks[1]);
}

void test_pattern_stepper_time_going_backward_resyncs()
{
    PatternStepper s; Recorder r;
    r.advance(s, 1000 * kPatternStepMs);
    TEST_ASSERT_TRUE(r.advance(s, 400 * kPatternStepMs));  // clock hard-set backward
    TEST_ASSERT_EQUAL_size_t(2, r.ticks.size());
    TEST_ASSERT_EQUAL_UINT32(400 * kPatternStepMs, r.ticks[1]);
}

void test_pattern_stepper_reset_renders_current_tick_only()
{
    PatternStepper s; Recorder r;
    r.advance(s, 100 * kPatternStepMs);
    s.reset();
    r.advance(s, 103 * kPatternStepMs);
    TEST_ASSERT_EQUAL_size_t(2, r.ticks.size());
}

void pattern_stepper_tests()
{
    RUN_TEST(test_pattern_stepper_first_call_renders_current_tick);
    RUN_TEST(test_pattern_stepper_same_tick_does_not_render);
    RUN_TEST(test_pattern_stepper_renders_each_missed_tick_in_order);
    RUN_TEST(test_pattern_stepper_long_stall_resyncs);
    RUN_TEST(test_pattern_stepper_time_going_backward_resyncs);
    RUN_TEST(test_pattern_stepper_reset_renders_current_tick_only);
}
