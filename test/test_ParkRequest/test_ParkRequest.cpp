#include <unity.h>

#include "ParkRequest.h"

void setUp() {}
void tearDown() {}

void an_unasked_worker_runs()
{
    ParkRequest p;
    TEST_ASSERT_FALSE(p.wanted());
    TEST_ASSERT_FALSE(p.park());
    TEST_ASSERT_FALSE(p.parked());
}

void an_asked_worker_parks_for_good()
{
    ParkRequest p;
    p.ask();
    TEST_ASSERT_TRUE(p.wanted());
    TEST_ASSERT_FALSE(p.parked());
    TEST_ASSERT_TRUE(p.park());
    TEST_ASSERT_TRUE(p.parked());
    TEST_ASSERT_FALSE(p.withdraw());
    TEST_ASSERT_TRUE(p.park());
    TEST_ASSERT_TRUE(p.parked());
}

void a_withdrawn_request_lets_the_worker_carry_on()
{
    ParkRequest p;
    p.ask();
    TEST_ASSERT_TRUE(p.withdraw());
    TEST_ASSERT_FALSE(p.wanted());
    TEST_ASSERT_FALSE(p.park());
    TEST_ASSERT_FALSE(p.parked());
}

void a_request_asked_again_after_a_withdrawal_parks()
{
    ParkRequest p;
    p.ask();
    TEST_ASSERT_TRUE(p.withdraw());
    p.ask();
    TEST_ASSERT_TRUE(p.park());
    TEST_ASSERT_TRUE(p.parked());
}

void a_park_after_a_withdrawal_answers_running_every_time()
{
    ParkRequest p;
    p.ask();
    TEST_ASSERT_TRUE(p.withdraw());
    TEST_ASSERT_FALSE(p.park());
    TEST_ASSERT_FALSE(p.park());
    TEST_ASSERT_FALSE(p.parked());
    TEST_ASSERT_TRUE(p.withdraw());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(an_unasked_worker_runs);
    RUN_TEST(an_asked_worker_parks_for_good);
    RUN_TEST(a_withdrawn_request_lets_the_worker_carry_on);
    RUN_TEST(a_request_asked_again_after_a_withdrawal_parks);
    RUN_TEST(a_park_after_a_withdrawal_answers_running_every_time);
    return UNITY_END();
}
