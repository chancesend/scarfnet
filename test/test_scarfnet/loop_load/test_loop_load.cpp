#include <unity.h>
#include <loop_load.h>

using namespace Scarfnet;

void test_loop_load_empty_reports_zero()
{
    LoopLoad l;
    TEST_ASSERT_EQUAL_UINT32(0, l.avgBusyUs());
    TEST_ASSERT_EQUAL_UINT32(0, l.maxBusyUs);
}

void test_loop_load_summarizes_passes()
{
    LoopLoad l;
    l.record(1000, false);
    l.record(3000, false);
    l.record(8000, true);
    TEST_ASSERT_EQUAL_UINT32(3, l.passes);
    TEST_ASSERT_EQUAL_UINT32(4000, l.avgBusyUs());
    TEST_ASSERT_EQUAL_UINT32(8000, l.maxBusyUs);
    TEST_ASSERT_EQUAL_UINT32(1, l.overruns);
}

void test_loop_load_reset_clears()
{
    LoopLoad l;
    l.record(5000, true);
    l.reset();
    TEST_ASSERT_EQUAL_UINT32(0, l.passes);
    TEST_ASSERT_EQUAL_UINT32(0, l.maxBusyUs);
    TEST_ASSERT_EQUAL_UINT32(0, l.overruns);
}

void test_cpu_load_is_the_share_not_idle()
{
    TEST_ASSERT_EQUAL_UINT32(250, cpuLoadPermille(45000, 60000));
    TEST_ASSERT_EQUAL_UINT32(1000, cpuLoadPermille(0, 60000));
    TEST_ASSERT_EQUAL_UINT32(0, cpuLoadPermille(60000, 60000));
}

void test_cpu_load_handles_degenerate_intervals()
{
    TEST_ASSERT_EQUAL_UINT32(0, cpuLoadPermille(0, 0));
    TEST_ASSERT_EQUAL_UINT32(0, cpuLoadPermille(60001, 60000));  // clocks sampled a hair apart
    TEST_ASSERT_EQUAL_UINT32(500, cpuLoadPermille(30ull * 1000 * 1000, 60ull * 1000 * 1000));
}

void loop_load_tests()
{
    RUN_TEST(test_loop_load_empty_reports_zero);
    RUN_TEST(test_loop_load_summarizes_passes);
    RUN_TEST(test_loop_load_reset_clears);
    RUN_TEST(test_cpu_load_is_the_share_not_idle);
    RUN_TEST(test_cpu_load_handles_degenerate_intervals);
}
