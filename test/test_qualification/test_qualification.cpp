// Startup qualification of control input, both platforms.

#include <unity.h>

#include "Qualification.h"

void setUp() {}
void tearDown() {}

namespace
{

// Drives n polls of a given result, advancing the clock by the poll period.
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

// ---- condition A: the guard seen asserted, then clear ----------------------

static void condition_a_needs_asserted_then_clear()
{
    BetaflightQualification q;
    q.setFailsafeDelay(50); // 5.0 s, far beyond anything this test spends
    uint32_t t = 0;

    poll(q, Observation::GuardAsserted, 3, t);
    TEST_ASSERT_FALSE(q.qualified());

    q.observe(Observation::GuardClear, t);
    TEST_ASSERT_TRUE_MESSAGE(q.qualified(),
                             "guard observed asserted then clear must qualify immediately");
}

static void a_clear_guard_alone_is_not_condition_a()
{
    // A clear guard is not proof that valid RC data was ever received.
    BetaflightQualification q;
    q.setFailsafeDelay(50);
    uint32_t t = 0;

    poll(q, Observation::GuardClear, 4, t);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "qualified on a clear guard before the FC's no-RX window was excluded");
}

// ---- condition B: clear for longer than the grace, and its two formulae ----

static void the_grace_and_margin_formulae_are_as_written()
{
    // margin = max(2 x poll period, 100)
    // grace  = max(failsafe_delay x 100, 100) + margin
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
    TEST_ASSERT_EQUAL_UINT32(100, fast.marginMs()); // the 100 ms floor on margin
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
        // One short of the grace: still unqualified.
        while (t < expected[i])
        {
            q.observe(Observation::GuardClear, t);
            TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                                      "condition B qualified before the grace elapsed");
            t += 100;
        }
        // Strictly LONGER than grace.
        q.observe(Observation::GuardClear, expected[i] + 1);
        TEST_ASSERT_TRUE(q.qualified());
    }
}

// ---- the 100 ms floor on failsafe_delay ------------------------------------

static void a_failsafe_delay_of_zero_gets_the_hundred_millisecond_floor()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(0);

    // Not zero grace: max(0, 100) + max(200, 100) = 300.
    TEST_ASSERT_EQUAL_UINT32(300, q.graceMs());

    uint32_t t = 0;
    q.observe(Observation::GuardClear, t);
    TEST_ASSERT_FALSE(q.qualified());
    q.observe(Observation::GuardClear, 300);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(), "grace must be exceeded, not merely met");
    q.observe(Observation::GuardClear, 301);
    TEST_ASSERT_TRUE(q.qualified());
}

// ---- continuity measured in observations, not wall time --------------------

static void a_failed_transaction_extends_the_interval()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(0); // grace 300

    uint32_t t = 0;
    q.observe(Observation::GuardClear, t);
    t += 100; // opens at 0, deadline 300
    q.observe(Observation::Failed, t);
    t += 100; // deadline 400
    q.observe(Observation::Failed, t);
    t += 100; // deadline 500

    q.observe(Observation::GuardClear, 480);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "two failed transactions did not extend the condition-B interval");

    q.observe(Observation::GuardClear, 501);
    TEST_ASSERT_TRUE(q.qualified());
}

static void an_interval_with_no_successful_observation_never_qualifies()
{
    // "whatever its duration" -- so run it far past any plausible grace.
    BetaflightQualification q(100);
    q.setFailsafeDelay(0);

    uint32_t t = 0;
    poll(q, Observation::Failed, 500, t);
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "an interval containing no successful observation qualified on elapsed time");

    // And the very first success still must not qualify, because every failure
    // pushed the deadline out with it.
    q.observe(Observation::GuardClear, t);
    TEST_ASSERT_FALSE(q.qualified());
}

// ---- no MSP_FAILSAFE_CONFIG: condition A only ------------------------------

static void without_failsafe_config_only_condition_a_can_qualify()
{
    BetaflightQualification q(100);
    q.failsafeDelayUnavailable();

    uint32_t t = 0;
    poll(q, Observation::GuardClear, 200, t); // 20 seconds of clear guard
    TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                              "condition B qualified with no failsafe_delay; there is no safe fallback");

    q.observe(Observation::GuardAsserted, t);
    t += 100;
    q.observe(Observation::GuardClear, t);
    TEST_ASSERT_TRUE_MESSAGE(q.qualified(), "condition A must remain available");
}

// ---- never qualified by elapsed time alone ---------------------------------

static void qualification_is_not_inferred_from_elapsed_time_alone()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(5);

    // Time passes, but nothing is ever observed.
    TEST_ASSERT_FALSE(q.qualified());
}

// ---- the grace clock restarts on any FC re-detection -----------------------

static void re_detection_restarts_the_grace_clock()
{
    BetaflightQualification q(100);
    q.setFailsafeDelay(0); // grace 300

    uint32_t t = 0;
    q.observe(Observation::GuardClear, t);
    q.observe(Observation::GuardClear, 250);
    TEST_ASSERT_FALSE(q.qualified());

    q.redetected();

    // The old interval must not carry over: 301 is past the ORIGINAL deadline.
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

    // A later assert is a runtime freeze, not a return to UNQUALIFIED.
    poll(q, Observation::GuardAsserted, 5, t);
    TEST_ASSERT_TRUE(q.qualified());
    poll(q, Observation::Failed, 5, t);
    TEST_ASSERT_TRUE(q.qualified());
}

// ---- INAV: ARMING_DISABLED_RC_LINK, no timer, never a runtime gate ---------

static void inav_qualifies_on_disarmed_and_link_up()
{
    InavQualification q;
    TEST_ASSERT_FALSE(q.qualified());

    q.observe(true, false); // armed
    TEST_ASSERT_FALSE(q.qualified());

    q.observe(false, true); // disarmed but no RC link
    TEST_ASSERT_FALSE(q.qualified());

    q.observe(false, false);
    TEST_ASSERT_TRUE(q.qualified());
}

static void inav_does_not_read_armed_again_once_qualified()
{
    InavQualification q;
    q.observe(false, false);
    TEST_ASSERT_TRUE(q.qualified());

    // Arming must not un-qualify: the flag is not a runtime validity gate.
    q.observe(true, true);
    TEST_ASSERT_TRUE_MESSAGE(q.qualified(),
                             "ARMED was read again for control after qualification");
}

static void a_bridge_that_reboots_while_armed_stays_unqualified()
{
    // ARMING_DISABLED_RC_LINK is not maintained while armed, so a bridge that
    // reboots armed cannot qualify until the FC disarms, and performs no
    // camera-control transitions for the rest of the flight.
    InavQualification q;

    for (int i = 0; i < 100; i++)
    {
        q.observe(true, false); // armed, flag stale-clear
        TEST_ASSERT_FALSE_MESSAGE(q.qualified(),
                                  "qualified while armed on a stale ARMING_DISABLED_RC_LINK");
    }

    q.observe(false, false); // the aircraft disarms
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
