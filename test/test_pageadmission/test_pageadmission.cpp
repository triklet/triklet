// A page file's admission: one body in flight, the rest wait in order, and the
// heap guard applies when a request's turn comes.

#include <unity.h>

#include "PageAdmission.h"

void setUp() {}
void tearDown() {}

static const size_t kCapacity = 6;

static void expect(PageAdmit want, PageAdmit got)
{
    TEST_ASSERT_EQUAL_INT((int)want, (int)got);
}

static void the_first_request_is_sent()
{
    expect(PageAdmit::Send, pageAdmit(false, 0, kCapacity, false, true));
}

static void a_request_behind_a_body_in_flight_waits()
{
    expect(PageAdmit::Wait, pageAdmit(true, 0, kCapacity, false, true));
}

static void a_request_behind_one_waiting_waits_although_nothing_is_in_flight()
{
    // Between a body's end and the next one's start, order still holds.
    expect(PageAdmit::Wait, pageAdmit(true, 1, kCapacity, false, true));
}

static void the_request_past_the_queue_is_busy()
{
    expect(PageAdmit::Wait, pageAdmit(true, kCapacity - 1, kCapacity, false, true));
    expect(PageAdmit::Busy, pageAdmit(true, kCapacity, kCapacity, false, true));
}

static void a_turn_short_of_heap_is_busy()
{
    expect(PageAdmit::Busy, pageAdmit(false, 0, kCapacity, true, true));
}

static void the_heap_is_tested_only_when_the_turn_comes()
{
    expect(PageAdmit::Wait, pageAdmit(true, 0, kCapacity, true, true));
}

static void a_file_that_cannot_be_retried_is_never_busy()
{
    expect(PageAdmit::Send, pageAdmit(false, 0, kCapacity, true, false));
    expect(PageAdmit::Wait, pageAdmit(true, 0, kCapacity, true, false));
    expect(PageAdmit::Send, pageAdmit(true, kCapacity, kCapacity, false, false));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_first_request_is_sent);
    RUN_TEST(a_request_behind_a_body_in_flight_waits);
    RUN_TEST(a_request_behind_one_waiting_waits_although_nothing_is_in_flight);
    RUN_TEST(the_request_past_the_queue_is_busy);
    RUN_TEST(a_turn_short_of_heap_is_busy);
    RUN_TEST(the_heap_is_tested_only_when_the_turn_comes);
    RUN_TEST(a_file_that_cannot_be_retried_is_never_busy);
    return UNITY_END();
}
