// The Push Button primitive: two consecutive samples, the 250 ms minimum hold
// at the 10 Hz poll, the 400 ms minimum interval, a press lost while frozen,
// each qualifying sample bracketed on its own, and the re-baseline that never
// emits a press.

#include <unity.h>

#include "PushButton.h"

void setUp() {}
void tearDown() {}

// ---- PushButton: two consecutive samples, and the minimum hold ------------

static void one_active_sample_is_not_a_press()
{
    PushButton pb;
    TEST_ASSERT_FALSE(pb.update(true, true, 0));
}

static void two_consecutive_active_samples_emit_once()
{
    PushButton pb;
    TEST_ASSERT_FALSE(pb.update(true, true, 0));
    TEST_ASSERT_TRUE(pb.update(true, true, 50));

    // Holding does not re-emit; entry is the event.
    TEST_ASSERT_FALSE(pb.update(true, true, 100));
    TEST_ASSERT_FALSE(pb.update(true, true, 5000));
}

static void a_gap_breaks_the_consecutive_pair()
{
    PushButton pb;
    TEST_ASSERT_FALSE(pb.update(true, true, 0));
    TEST_ASSERT_FALSE(pb.update(false, true, 50));
    TEST_ASSERT_FALSE(pb.update(true, true, 100)); // count restarts
    TEST_ASSERT_TRUE(pb.update(true, true, 150));
}

static void a_two_hundred_and_fifty_millisecond_hold_is_detected_at_10hz()
{
    // The documented 250 ms minimum hold, sampled at the 10 Hz control poll in
    // the adverse phase: the hold begins just after a sample, so only two fall
    // inside it.
    PushButton pb;
    bool fired = false;
    for (uint32_t t = 100; t <= 250; t += 100)
    {
        fired = pb.update(true, true, t) || fired;
    }
    TEST_ASSERT_TRUE(fired);
}

// ---- PushButton: the minimum interval, and no deferral --------------------

static void a_second_press_inside_the_interval_is_discarded_not_deferred()
{
    PushButton pb;
    pb.update(true, true, 0);
    TEST_ASSERT_TRUE(pb.update(true, true, 50)); // event at t=50

    // Release and press again well inside the 400 ms interval.
    TEST_ASSERT_FALSE(pb.update(false, true, 100));
    TEST_ASSERT_FALSE(pb.update(true, true, 150));
    TEST_ASSERT_FALSE(pb.update(true, true, 200)); // qualifies, but suppressed

    // The press is CONSUMED. Holding past the interval must not deliver it
    // late -- a deferred press is a second toggle arriving at a moment the
    // pilot has stopped associating with their own input.
    for (uint32_t t = 250; t <= 2000; t += 50)
    {
        TEST_ASSERT_FALSE_MESSAGE(pb.update(true, true, t),
                                  "a press discarded inside the interval was re-emitted when it expired");
    }
}

static void a_press_after_the_interval_is_emitted()
{
    PushButton pb;
    pb.update(true, true, 0);
    TEST_ASSERT_TRUE(pb.update(true, true, 50));

    TEST_ASSERT_FALSE(pb.update(false, true, 500));
    TEST_ASSERT_FALSE(pb.update(true, true, 550));
    TEST_ASSERT_TRUE(pb.update(true, true, 600));
}

// ---- PushButton: each qualifying sample bracketed --------------------------

static void a_pair_containing_an_unbracketed_sample_is_discarded()
{
    // Both qualifying samples must individually pass their validity bracket.
    PushButton pb;
    TEST_ASSERT_FALSE(pb.update(true, true, 0));
    TEST_ASSERT_FALSE(pb.update(true, false, 50)); // failed its bracket
    TEST_ASSERT_FALSE_MESSAGE(pb.update(true, true, 100),
                              "the pair (invalid, valid) must not commit a press");
    TEST_ASSERT_TRUE(pb.update(true, true, 150)); // (valid, valid) does
}

static void a_press_entirely_inside_a_freeze_is_lost()
{
    // A press while frozen is lost: the press happens, the samples are frozen,
    // nothing is emitted -- and nothing is emitted later either.
    PushButton pb;
    for (uint32_t t = 0; t <= 400; t += 50)
    {
        TEST_ASSERT_FALSE(pb.update(true, false, t));
    }
    // The switch is still held when validity returns; that is not a new entry
    // for the two-sample rule, but it IS a fresh pair, and only committing the
    // frozen press is forbidden. Releasing first is the clean case.
    TEST_ASSERT_FALSE(pb.update(false, true, 450));
    TEST_ASSERT_FALSE(pb.update(true, true, 500));
    TEST_ASSERT_TRUE(pb.update(true, true, 550));
}

// ---- the re-baseline -------------------------------------------------------

static void baselining_inside_the_range_emits_no_edge()
{
    // The first qualified sample may reconcile a level control; it shall never
    // generate an edge event. For a Push Button that means: start inside the
    // range and nothing fires until it is left and re-entered.
    PushButton pb;
    pb.baseline(true);

    for (uint32_t t = 0; t <= 2000; t += 50)
    {
        TEST_ASSERT_FALSE_MESSAGE(pb.update(true, true, t),
                                  "a re-baseline inside the range generated an edge");
    }

    TEST_ASSERT_FALSE(pb.update(false, true, 2050));
    TEST_ASSERT_FALSE(pb.update(true, true, 2100));
    TEST_ASSERT_TRUE(pb.update(true, true, 2150));
}

static void baselining_outside_the_range_arms_normally()
{
    PushButton pb;
    pb.baseline(false);
    TEST_ASSERT_FALSE(pb.update(true, true, 0));
    TEST_ASSERT_TRUE(pb.update(true, true, 50));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(one_active_sample_is_not_a_press);
    RUN_TEST(two_consecutive_active_samples_emit_once);
    RUN_TEST(a_gap_breaks_the_consecutive_pair);
    RUN_TEST(a_two_hundred_and_fifty_millisecond_hold_is_detected_at_10hz);
    RUN_TEST(a_second_press_inside_the_interval_is_discarded_not_deferred);
    RUN_TEST(a_press_after_the_interval_is_emitted);
    RUN_TEST(a_pair_containing_an_unbracketed_sample_is_discarded);
    RUN_TEST(a_press_entirely_inside_a_freeze_is_lost);
    RUN_TEST(baselining_inside_the_range_emits_no_edge);
    RUN_TEST(baselining_outside_the_range_arms_normally);
    return UNITY_END();
}
