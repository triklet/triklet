// Snapshot::latest over RingPort: the read a flag or a counter takes when it
// has a value to stand in before the first publish.

#include <unity.h>

#include "RtosQueue.h"

void setUp() {}
void tearDown() {}

void the_stand_in_is_read_before_the_first_publish()
{
    RtosSnapshot<bool> s;
    s.begin();
    TEST_ASSERT_TRUE(s.latest(true));
    TEST_ASSERT_FALSE(s.latest(false));
}

void the_last_published_is_read_after_it()
{
    RtosSnapshot<uint8_t> s;
    s.begin();
    s.publish(1);
    s.publish(2);
    TEST_ASSERT_EQUAL_UINT8(2, s.latest(9));
    TEST_ASSERT_EQUAL_UINT8(2, s.latest(9));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_stand_in_is_read_before_the_first_publish);
    RUN_TEST(the_last_published_is_read_after_it);
    return UNITY_END();
}
