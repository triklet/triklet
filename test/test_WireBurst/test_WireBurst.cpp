// WireBurst's contract over the RX FIFO's write address; the caller restarts it
// after each reading, as FcSerial does with the counters.

#include <stdint.h>
#include <unity.h>

#include "WireBurst.h"

void setUp() {}
void tearDown() {}

void a_burst_closes_on_the_first_pass_that_stores_nothing()
{
    WireBurst b;
    b.restarted(5);
    TEST_ASSERT_FALSE(b.closed(5));
    TEST_ASSERT_FALSE(b.closed(20));
    TEST_ASSERT_FALSE(b.closed(41));
    TEST_ASSERT_TRUE(b.closed(41));
}

void a_quiet_dwell_never_closes_a_burst()
{
    WireBurst b;
    b.restarted(41);
    for (int i = 0; i < 3; i++)
    {
        TEST_ASSERT_FALSE(b.closed(41));
    }
}

void a_restart_after_the_reading_opens_the_next_burst_where_it_stands()
{
    WireBurst b;
    b.restarted(5);
    b.closed(41);
    TEST_ASSERT_TRUE(b.closed(41));
    b.restarted(41);
    TEST_ASSERT_FALSE(b.closed(41));
    TEST_ASSERT_FALSE(b.closed(50));
    TEST_ASSERT_TRUE(b.closed(50));
}

// A wrap back to the start reads as no traffic until the next byte.
void a_burst_that_wraps_to_the_start_waits_for_the_next_byte()
{
    WireBurst b;
    b.restarted(5);
    TEST_ASSERT_FALSE(b.closed(100));
    TEST_ASSERT_FALSE(b.closed(5));
    TEST_ASSERT_FALSE(b.closed(5));
    TEST_ASSERT_FALSE(b.closed(6));
    TEST_ASSERT_TRUE(b.closed(6));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_burst_closes_on_the_first_pass_that_stores_nothing);
    RUN_TEST(a_quiet_dwell_never_closes_a_burst);
    RUN_TEST(a_restart_after_the_reading_opens_the_next_burst_where_it_stands);
    RUN_TEST(a_burst_that_wraps_to_the_start_waits_for_the_next_byte);
    return UNITY_END();
}
