// Queue's contract over RingPort, lib/Rtos's host half: the order records
// come out in, what an empty queue answers, and what a full queue does with a
// record. The FreeRTOS port is not covered here.

#include <unity.h>

#include "RtosQueue.h"

namespace
{

struct Rec
{
    uint8_t kind;
    uint32_t value;
};

typedef RtosQueue<Rec, 3> Q3;

void fill(Q3 &q)
{
    q.begin();
    for (uint32_t i = 0; i < 3; i++)
    {
        TEST_ASSERT_TRUE(q.send(Rec{1, i}));
    }
}

} // namespace

void setUp() {}
void tearDown() {}

void records_come_out_in_the_order_sent()
{
    Q3 q;
    fill(q);
    Rec r;
    for (uint32_t i = 0; i < 3; i++)
    {
        TEST_ASSERT_TRUE(q.receive(r, 0));
        TEST_ASSERT_EQUAL_UINT32(i, r.value);
    }
    TEST_ASSERT_FALSE(q.receive(r, 0));
}

void a_receive_on_an_empty_queue_returns_nothing()
{
    Q3 q;
    q.begin();
    Rec r{7, 7};
    TEST_ASSERT_FALSE(q.receive(r, 1));
    TEST_ASSERT_EQUAL_UINT32(7, r.value);
}

void a_full_queue_counts_every_refusal_and_takes_a_send_once_room_is_freed()
{
    Q3 q;
    fill(q);
    TEST_ASSERT_EQUAL_UINT32(0, q.dropped());
    TEST_ASSERT_FALSE(q.send(Rec{1, 98}));
    TEST_ASSERT_FALSE(q.send(Rec{1, 99}));
    TEST_ASSERT_EQUAL_UINT32(2, q.dropped());

    // What was queued is untouched; the room a receive frees takes a send, and
    // the count stays what it was.
    Rec r;
    TEST_ASSERT_TRUE(q.receive(r, 0));
    TEST_ASSERT_EQUAL_UINT32(0, r.value);
    TEST_ASSERT_TRUE(q.send(Rec{1, 4}));
    TEST_ASSERT_EQUAL_UINT32(2, q.dropped());
    TEST_ASSERT_TRUE(q.receive(r, 0));
    TEST_ASSERT_EQUAL_UINT32(1, r.value);
    TEST_ASSERT_TRUE(q.receive(r, 0));
    TEST_ASSERT_EQUAL_UINT32(2, r.value);
    TEST_ASSERT_TRUE(q.receive(r, 0));
    TEST_ASSERT_EQUAL_UINT32(4, r.value);
    TEST_ASSERT_FALSE(q.receive(r, 0));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(records_come_out_in_the_order_sent);
    RUN_TEST(a_receive_on_an_empty_queue_returns_nothing);
    RUN_TEST(a_full_queue_counts_every_refusal_and_takes_a_send_once_room_is_freed);
    return UNITY_END();
}
