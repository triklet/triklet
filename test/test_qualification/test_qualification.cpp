#include <unity.h>

#include "Qualification.h"

void setUp() {}
void tearDown() {}

namespace
{
void poll(BetaflightQualification &q, Observation o, int n, uint32_t &t,
          uint32_t period = 100)
{
    for (int i = 0; i < n; i++)
    {
        q.observe(o, t);
        t += period;
    }
}

} // namespace

static void condition_a_needs_asserted_then_clear()
{
    BetaflightQualification q;
    q.setFailsafeDelay(50);
    uint32_t t = 0;

    poll(q, Observation::GuardAsserted, 3, t);
    TEST_ASSERT_FALSE(q.qualified());

    q.observe(Observation::GuardClear, t);
    TEST_ASSERT_TRUE_MESSAGE(q.qualified(),
                             "guard observed asserted then clear must qualify immediately");
}

static void a_clear_guard_alone_is_not_condition_a()
{
    BetaflightQualification q;
    q.setFailsafeDelay(50);
    uint32_t t = 0;

    poll(q, Observation::GuardClear, 4, t);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "qualified on a clear guard before the FC's no-RX window was excluded");
}

static void the_grace_and_margin_formulae_are_as_written()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(5);
    TEST_ASSERT_EQUAL_UINT32(200, q.marginMs());
    TEST_ASSERT_EQUAL_UINT32(500 + 200, q.graceMs());

    BetaflightQualification slow(250);
    slow.setFailsafeDelay(15);
    TEST_ASSERT_EQUAL_UINT32(500, slow.marginMs());
    TEST_ASSERT_EQUAL_UINT32(1500 + 500, slow.graceMs());

    BetaflightQualification fast(20);
    fast.setFailsafeDelay(50);
    TEST_ASSERT_EQUAL_UINT32(100, fast.marginMs());
    TEST_ASSERT_EQUAL_UINT32(5000 + 100, fast.graceMs());
}

static void grace_tracks_failsafe_delay_at_five_fifteen_and_fifty()
{
    const uint8_t tenths[3] = {5, 15, 50};
    const uint32_t expected[3] = {500 + 200, 1500 + 200, 5000 + 200};

    for (int i = 0; i < 3; i++)
    {
        BetaflightQualification q(100);
        q.setFailsafeDelay(tenths[i]);
        TEST_ASSERT_EQUAL_UINT32(expected[i], q.graceMs());

        uint32_t t = 0;
        while (t < expected[i])
        {
            q.observe(Observation::GuardClear, t);
            TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                                      "condition B qualified before the grace elapsed");
            t += 100;
        }
        q.observe(Observation::GuardClear, expected[i] + 1);
        TEST_ASSERT_TRUE(q.qualified());
    }
}

static void a_failsafe_delay_of_zero_gets_the_hundred_millisecond_floor()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(0);

    TEST_ASSERT_EQUAL_UINT32(300, q.graceMs());

    uint32_t t = 0;
    q.observe(Observation::GuardClear, t);
    TEST_ASSERT_FALSE(q.qualified());
    q.observe(Observation::GuardClear, 300);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(), "grace must be exceeded, not merely met");
    q.observe(Observation::GuardClear, 301);
    TEST_ASSERT_TRUE(q.qualified());
}

static void a_failed_transaction_extends_the_interval()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(0);

    uint32_t t = 0;
    q.observe(Observation::GuardClear, t);
    t += 100;
    q.observe(Observation::Failed, t);
    t += 100;
    q.observe(Observation::Failed, t);
    t += 100;

    q.observe(Observation::GuardClear, 480);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "two failed transactions did not extend the condition-B interval");

    q.observe(Observation::GuardClear, 501);
    TEST_ASSERT_TRUE(q.qualified());
}

static void an_interval_with_no_successful_observation_never_qualifies()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(0);

    uint32_t t = 0;
    poll(q, Observation::Failed, 500, t);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "an interval containing no successful observation qualified on elapsed time");

    q.observe(Observation::GuardClear, t);
    TEST_ASSERT_FALSE(q.qualified());
}

static void without_failsafe_config_only_condition_a_can_qualify()
{
    BetaflightQualification q(100);
    q.failsafeDelayUnavailable();

    uint32_t t = 0;
    poll(q, Observation::GuardClear, 200, t);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "condition B qualified with no failsafe_delay; there is no safe fallback");

    q.observe(Observation::GuardAsserted, t);
    t += 100;
    q.observe(Observation::GuardClear, t);
    TEST_ASSERT_TRUE_MESSAGE(q.qualified(), "condition A must remain available");
}

static void qualification_is_not_inferred_from_elapsed_time_alone()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(5);

    TEST_ASSERT_FALSE(q.qualified());
}

static void re_detection_restarts_the_grace_clock()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(0);

    uint32_t t = 0;
    q.observe(Observation::GuardClear, t);
    q.observe(Observation::GuardClear, 250);
    TEST_ASSERT_FALSE(q.qualified());

    q.redetected();

    q.observe(Observation::GuardClear, 301);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "the grace clock survived an FC re-detection");

    q.observe(Observation::GuardClear, 301 + 301);
    TEST_ASSERT_TRUE(q.qualified());
}

static void re_detection_also_forgets_a_seen_assertion()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(50);

    uint32_t t = 0;
    q.observe(Observation::GuardAsserted, t);
    t += 100;
    q.redetected();

    q.observe(Observation::GuardClear, t);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "an assertion observed before re-detection satisfied condition A after it");
}

static void qualification_is_sticky_once_reached()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(50);
    uint32_t t = 0;

    q.observe(Observation::GuardAsserted, t);
    t += 100;
    q.observe(Observation::GuardClear, t);
    t += 100;
    TEST_ASSERT_TRUE(q.qualified());

    poll(q, Observation::GuardAsserted, 5, t);
    TEST_ASSERT_TRUE(q.qualified());
    poll(q, Observation::Failed, 5, t);
    TEST_ASSERT_TRUE(q.qualified());
}

static void inav_qualifies_on_disarmed_and_link_up()
{
    InavQualification q;
    TEST_ASSERT_FALSE(q.qualified());

    q.observe(true, false);
    TEST_ASSERT_FALSE(q.qualified());

    q.observe(false, true);
    TEST_ASSERT_FALSE(q.qualified());

    q.observe(false, false);
    TEST_ASSERT_TRUE(q.qualified());
}

static void inav_does_not_read_armed_again_once_qualified()
{
    InavQualification q;
    q.observe(false, false);
    TEST_ASSERT_TRUE(q.qualified());

    q.observe(true, true);
    TEST_ASSERT_TRUE_MESSAGE(q.qualified(),
                             "ARMED was read again for control after qualification");
}

static void a_bridge_that_reboots_while_armed_stays_unqualified()
{
    InavQualification q;

    for (int i = 0; i < 100; i++)
    {
        q.observe(true, false);
        TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                                  "qualified while armed on a stale ARMING_DISABLED_RC_LINK");
    }

    q.observe(false, false);
    TEST_ASSERT_TRUE(q.qualified());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(condition_a_needs_asserted_then_clear);
    RUN_TEST(a_clear_guard_alone_is_not_condition_a);
    RUN_TEST(the_grace_and_margin_formulae_are_as_written);
    RUN_TEST(grace_tracks_failsafe_delay_at_five_fifteen_and_fifty);
    RUN_TEST(a_failsafe_delay_of_zero_gets_the_hundred_millisecond_floor);
    RUN_TEST(a_failed_transaction_extends_the_interval);
    RUN_TEST(an_interval_with_no_successful_observation_never_qualifies);
    RUN_TEST(without_failsafe_config_only_condition_a_can_qualify);
    RUN_TEST(qualification_is_not_inferred_from_elapsed_time_alone);
    RUN_TEST(re_detection_restarts_the_grace_clock);
    RUN_TEST(re_detection_also_forgets_a_seen_assertion);
    RUN_TEST(qualification_is_sticky_once_reached);
    RUN_TEST(inav_qualifies_on_disarmed_and_link_up);
    RUN_TEST(inav_does_not_read_armed_again_once_qualified);
    RUN_TEST(a_bridge_that_reboots_while_armed_stays_unqualified);
    return UNITY_END();
}
