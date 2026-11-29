#include <unity.h>
#include <press_timing.h>

using Scarfnet::pressTimeMs;

void test_press_time_uses_edge_inside_poll_window()
{
    TEST_ASSERT_EQUAL_UINT32(1012, pressTimeMs(true, 1012, 1000, 1050));
    TEST_ASSERT_EQUAL_UINT32(1050, pressTimeMs(true, 1050, 1000, 1050));  // edge at the poll itself
}

void test_press_time_falls_back_to_poll_without_edge()
{
    TEST_ASSERT_EQUAL_UINT32(1050, pressTimeMs(false, 0, 1000, 1050));
}

void test_press_time_rejects_edge_before_window()
{
    // A stale or spurious edge from before the previous poll.
    TEST_ASSERT_EQUAL_UINT32(1050, pressTimeMs(true, 990, 1000, 1050));
}

void test_press_time_rejects_edge_after_poll()
{
    TEST_ASSERT_EQUAL_UINT32(1050, pressTimeMs(true, 1060, 1000, 1050));
}

void test_press_time_across_millis_wrap()
{
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFF0u, pressTimeMs(true, 0xFFFFFFF0u, 0xFFFFFFE0u, 0x00000012u));
    TEST_ASSERT_EQUAL_UINT32(0x00000012u, pressTimeMs(true, 0xFFFFFFD0u, 0xFFFFFFE0u, 0x00000012u));
}

void press_timing_tests()
{
    RUN_TEST(test_press_time_uses_edge_inside_poll_window);
    RUN_TEST(test_press_time_falls_back_to_poll_without_edge);
    RUN_TEST(test_press_time_rejects_edge_before_window);
    RUN_TEST(test_press_time_rejects_edge_after_poll);
    RUN_TEST(test_press_time_across_millis_wrap);
}
