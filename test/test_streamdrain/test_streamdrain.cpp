// A stream's drain watch: timed out once a frame has waited its limit without
// the stream draining; a superseded stream has the shorter limit, from its
// notice or a later drain.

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

// With a frame still queued: not timed out just before `at`, timed out at it.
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
    // A frame held 14 s while the stream was newest: superseded, it still has
    // the whole shorter limit, not none.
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
    return UNITY_END();
}
