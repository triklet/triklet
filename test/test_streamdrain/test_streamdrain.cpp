#include <unity.h>

#include "StreamDrain.h"

void setUp() {}
void tearDown() {}

static const uint32_t kStart = 1000;

static StreamDrain opened(uint32_t start = kStart)
{
    StreamDrain d = {};
    d.open(start);
    return d;
}

static StreamDrain superseded(uint32_t notice)
{
    StreamDrain d = opened();
    d.supersede(notice);
    return d;
}

static void expiresAt(StreamDrain &d, uint32_t at)
{
    TEST_ASSERT_FALSE(d.poll(at - 1, 1));
    TEST_ASSERT_TRUE(d.poll(at, 1));
}

static void a_stream_that_drains_is_never_timed_out()
{
    StreamDrain d = opened();
    for (uint32_t t = kStart; t < kStart + 60000; t += 500)
    {
        TEST_ASSERT_FALSE(d.poll(t, 0));
    }
}

static void the_newest_stream_has_the_ack_timeout()
{
    StreamDrain d = opened();
    expiresAt(d, kStart + kSseAckTimeoutMs);
}

static void a_drain_starts_the_limit_again()
{
    StreamDrain d = opened();
    TEST_ASSERT_FALSE(d.poll(kStart + 10000, 1));
    TEST_ASSERT_FALSE(d.poll(kStart + 10500, 0));
    expiresAt(d, kStart + 10500 + kSseAckTimeoutMs);
}

static void a_superseded_stream_has_the_shorter_limit_from_its_notice()
{
    StreamDrain d = opened();
    const uint32_t notice = kStart + 14000;
    TEST_ASSERT_FALSE(d.poll(notice, 1));
    d.supersede(notice);
    expiresAt(d, notice + kSupersededAckMs);
}

static void a_superseded_stream_that_drains_is_left_to_close()
{
    const uint32_t notice = kStart + 2000;
    StreamDrain d = superseded(notice);
    size_t waiting = 0;
    for (uint32_t t = notice; t < notice + 10 * kSupersededAckMs; t += 500)
    {
        TEST_ASSERT_FALSE(d.poll(t, waiting));
        waiting ^= 1;
    }
}

static void a_superseded_stream_keeps_the_shorter_limit_after_a_drain()
{
    const uint32_t notice = kStart + 2000;
    StreamDrain d = superseded(notice);
    TEST_ASSERT_FALSE(d.poll(notice + 1000, 0));
    expiresAt(d, notice + 1000 + kSupersededAckMs);
}

static void the_clock_wrapping_does_not_time_a_stream_out()
{
    const uint32_t start = UINT32_MAX - 500;
    StreamDrain d = opened(start);
    TEST_ASSERT_FALSE(d.poll(start + 1000, 1));
    expiresAt(d, start + kSseAckTimeoutMs);
}

static const uint32_t kFileLimit = 5000;

static StreamDrain watched()
{
    StreamDrain d = {};
    d.watch(kStart, kFileLimit);
    return d;
}

static void a_page_file_acked_within_its_limit_is_never_timed_out()
{
    StreamDrain d = watched();
    for (uint32_t t = kStart; t < kStart + 60000; t += 500)
    {
        const size_t acked = (t - kStart) % 4500 == 0 ? 1460 : 0;
        TEST_ASSERT_FALSE(d.progress(t, acked, 2920));
    }
}

static void a_page_file_with_no_ack_is_timed_out_at_its_limit()
{
    StreamDrain d = watched();
    expiresAt(d, kStart + kFileLimit);
}

static void a_page_file_s_limit_runs_from_its_last_ack()
{
    StreamDrain d = watched();
    TEST_ASSERT_FALSE(d.progress(kStart + 3000, 1460, 1460));
    expiresAt(d, kStart + 3000 + kFileLimit);
}

static void a_page_file_with_nothing_unacked_is_never_timed_out()
{
    StreamDrain d = watched();
    TEST_ASSERT_FALSE(d.progress(kStart + 4 * kFileLimit, 0, 0));
    TEST_ASSERT_FALSE(d.progress(kStart + 5 * kFileLimit - 1, 0, 1));
}

static void a_newcomer_with_no_slot_takes_the_first_superseded_stream_s()
{
    const uint32_t opened[] = {7, 5, 9, 6};
    const bool none[4] = {};
    TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)streamToEvict(opened, none, 4, 2));
    TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)streamToEvict(opened, none, 4, 4));
    const bool all[] = {true, true, true, true};
    TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)streamToEvict(opened, all, 4, 2));
}

static void a_stream_done_with_its_notice_is_evicted_before_an_older_one()
{
    const uint32_t opened[] = {7, 5, 9, 6};
    const bool last[] = {false, false, false, true};
    TEST_ASSERT_EQUAL_UINT32(3, (uint32_t)streamToEvict(opened, last, 4, 2));
    const bool two[] = {true, false, false, true};
    TEST_ASSERT_EQUAL_UINT32(3, (uint32_t)streamToEvict(opened, two, 4, 2));
    const bool newest[] = {false, false, true, false};
    TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)streamToEvict(opened, newest, 4, 2));
}

static void the_newest_stream_is_never_the_one_evicted()
{
    const uint32_t opened[] = {UINT32_MAX - 1, UINT32_MAX, 0, UINT32_MAX - 2};
    const bool none[4] = {};
    TEST_ASSERT_EQUAL_UINT32(3, (uint32_t)streamToEvict(opened, none, 4, 2));
    const uint32_t two[] = {3, 4};
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)streamToEvict(two, none, 2, 1));
    TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)streamToEvict(two, none, 2, 0));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_stream_that_drains_is_never_timed_out);
    RUN_TEST(the_newest_stream_has_the_ack_timeout);
    RUN_TEST(a_drain_starts_the_limit_again);
    RUN_TEST(a_superseded_stream_has_the_shorter_limit_from_its_notice);
    RUN_TEST(a_superseded_stream_that_drains_is_left_to_close);
    RUN_TEST(a_superseded_stream_keeps_the_shorter_limit_after_a_drain);
    RUN_TEST(the_clock_wrapping_does_not_time_a_stream_out);
    RUN_TEST(a_page_file_acked_within_its_limit_is_never_timed_out);
    RUN_TEST(a_page_file_with_no_ack_is_timed_out_at_its_limit);
    RUN_TEST(a_page_file_s_limit_runs_from_its_last_ack);
    RUN_TEST(a_page_file_with_nothing_unacked_is_never_timed_out);
    RUN_TEST(a_newcomer_with_no_slot_takes_the_first_superseded_stream_s);
    RUN_TEST(a_stream_done_with_its_notice_is_evicted_before_an_older_one);
    RUN_TEST(the_newest_stream_is_never_the_one_evicted);
    return UNITY_END();
}
