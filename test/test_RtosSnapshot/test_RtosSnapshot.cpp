// Snapshot's contract over RingPort; test_Rtos covers the queue. The FreeRTOS
// port is not covered.

#include <unity.h>

#include "RtosQueue.h"

void setUp() {}
void tearDown() {}

void nothing_is_read_before_the_first_publish()
{
    RtosSnapshot<uint8_t> s;
    s.begin();
    uint8_t v = 7;
    TEST_ASSERT_FALSE(s.read(v));
    TEST_ASSERT_EQUAL_UINT8(7, v);
}

void a_reader_gets_the_last_published_and_reading_does_not_take_it()
{
    RtosSnapshot<uint8_t> s;
    s.begin();
    s.publish(1);
    s.publish(2);
    uint8_t v = 0;
    TEST_ASSERT_TRUE(s.read(v));
    TEST_ASSERT_EQUAL_UINT8(2, v);
    TEST_ASSERT_TRUE(s.read(v));
    TEST_ASSERT_EQUAL_UINT8(2, v);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(nothing_is_read_before_the_first_publish);
    RUN_TEST(a_reader_gets_the_last_published_and_reading_does_not_take_it);
    return UNITY_END();
}
