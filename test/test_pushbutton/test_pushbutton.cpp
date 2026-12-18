#include <unity.h>

#include "PushButton.h"

void setUp() {}
void tearDown() {}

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

    TEST_ASSERT_FALSE(pb.update(true, true, 100));
    TEST_ASSERT_FALSE(pb.update(true, true, 5000));
}

static void a_gap_breaks_the_consecutive_pair()
{
    PushButton pb;
    TEST_ASSERT_FALSE(pb.update(true, true, 0));
    TEST_ASSERT_FALSE(pb.update(false, true, 50));
    TEST_ASSERT_FALSE(pb.update(true, true, 100));
    TEST_ASSERT_TRUE(pb.update(true, true, 150));
}

static void a_two_hundred_and_fifty_millisecond_hold_is_detected_at_10hz()
{
    PushButton pb;
    bool fired = false;
    for (uint32_t t = 100; t <= 250; t += 100)
    {
        fired = pb.update(true, true, t) || fired;
    }
    TEST_ASSERT_TRUE(fired);
}

static void a_second_press_inside_the_interval_is_discarded_not_deferred()
{
    PushButton pb;
    pb.update(true, true, 0);
    TEST_ASSERT_TRUE(pb.update(true, true, 50));

    TEST_ASSERT_FALSE(pb.update(false, true, 100));
    TEST_ASSERT_FALSE(pb.update(true, true, 150));
    TEST_ASSERT_FALSE(pb.update(true, true, 200));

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

static void a_pair_containing_an_unbracketed_sample_is_discarded()
{
    PushButton pb;
    TEST_ASSERT_FALSE(pb.update(true, true, 0));
    TEST_ASSERT_FALSE(pb.update(true, false, 50));
    TEST_ASSERT_FALSE_MESSAGE(pb.update(true, true, 100),
                              "the pair (invalid, valid) must not commit a press");
    TEST_ASSERT_TRUE(pb.update(true, true, 150));
}

static void a_press_entirely_inside_a_freeze_is_lost()
{
    PushButton pb;
    for (uint32_t t = 0; t <= 400; t += 50)
    {
        TEST_ASSERT_FALSE(pb.update(true, false, t));
    }
    TEST_ASSERT_FALSE(pb.update(false, true, 450));
    TEST_ASSERT_FALSE(pb.update(true, true, 500));
    TEST_ASSERT_TRUE(pb.update(true, true, 550));
}

static void baselining_inside_the_range_emits_no_edge()
{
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
