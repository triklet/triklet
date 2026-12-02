// Queue::sendNewest over RingPort: a full queue gives up its oldest record.

#include <unity.h>

#include "RtosQueue.h"

void setUp() {}
void tearDown() {}

void a_queue_with_room_drops_nothing()
{
    RtosQueue<uint8_t, 2> q;
    q.begin();
    q.sendNewest(1);
    q.sendNewest(2);
    uint8_t out = 0;
    TEST_ASSERT_TRUE(q.receive(out, 0));
    TEST_ASSERT_EQUAL_UINT8(1, out);
    TEST_ASSERT_TRUE(q.receive(out, 0));
    TEST_ASSERT_EQUAL_UINT8(2, out);
    TEST_ASSERT_EQUAL_UINT32(0, q.dropped());
}

void a_full_queue_drops_the_oldest_and_counts_it()
{
    RtosQueue<uint8_t, 2> q;
    q.begin();
    for (uint8_t i = 1; i <= 5; i++)
    {
        q.sendNewest(i);
    }
    uint8_t out = 0;
    TEST_ASSERT_TRUE(q.receive(out, 0));
    TEST_ASSERT_EQUAL_UINT8(4, out);
    TEST_ASSERT_TRUE(q.receive(out, 0));
    TEST_ASSERT_EQUAL_UINT8(5, out);
    TEST_ASSERT_FALSE(q.receive(out, 0));
    TEST_ASSERT_EQUAL_UINT32(3, q.dropped());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_queue_with_room_drops_nothing);
    RUN_TEST(a_full_queue_drops_the_oldest_and_counts_it);
    return UNITY_END();
}
