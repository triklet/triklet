#include <unity.h>

#include "StableLevel.h"

void setUp() {}
void tearDown() {}

static void one_sample_is_not_a_change()
{
    StableLevel<bool> l;
    TEST_ASSERT_FALSE(l.update(true, true));
    TEST_ASSERT_FALSE(l.value());
}

static void two_consecutive_samples_change_it_once()
{
    StableLevel<bool> l;
    TEST_ASSERT_FALSE(l.update(true, true));
    TEST_ASSERT_TRUE(l.update(true, true));
    TEST_ASSERT_TRUE(l.value());

    TEST_ASSERT_FALSE(l.update(true, true));
    TEST_ASSERT_FALSE(l.update(true, true));
}

static void a_gap_breaks_the_consecutive_pair()
{
    StableLevel<bool> l;
    TEST_ASSERT_FALSE(l.update(true, true));
    TEST_ASSERT_FALSE(l.update(false, true));
    TEST_ASSERT_FALSE(l.update(true, true));
    TEST_ASSERT_TRUE(l.update(true, true));
}

static void a_two_hundred_and_fifty_millisecond_hold_is_detected_at_10hz()
{
    StableLevel<bool> l;
    bool changed = false;
    for (uint32_t t = 100; t <= 250; t += 100)
    {
        changed = l.update(true, true) || changed;
    }
    TEST_ASSERT_TRUE(changed);
}

static void one_sample_back_does_not_change_it_back()
{
    StableLevel<bool> l(true);
    TEST_ASSERT_FALSE(l.update(false, true));
    TEST_ASSERT_FALSE_MESSAGE(l.update(true, true), "a one-sample excursion changed the level");
    TEST_ASSERT_FALSE(l.update(true, true));
    TEST_ASSERT_TRUE(l.value());

    TEST_ASSERT_FALSE(l.update(false, true));
    TEST_ASSERT_TRUE(l.update(false, true));
    TEST_ASSERT_FALSE(l.value());
}

static void a_run_toward_one_level_restarts_on_another()
{
    StableLevel<uint8_t> l(0);
    TEST_ASSERT_FALSE(l.update(1, true));
    TEST_ASSERT_FALSE(l.update(2, true));
    TEST_ASSERT_TRUE(l.update(2, true));
    TEST_ASSERT_EQUAL_UINT8(2, l.value());
}

static void a_pair_containing_an_unbracketed_sample_is_discarded()
{
    for (int to = 0; to < 2; to++)
    {
        StableLevel<bool> l(to == 0);
        TEST_ASSERT_FALSE(l.update(to == 1, true));
        TEST_ASSERT_FALSE(l.update(to == 1, false));
        TEST_ASSERT_FALSE_MESSAGE(l.update(to == 1, true),
                                  "the pair (invalid, valid) must not change the level");
        TEST_ASSERT_TRUE(l.update(to == 1, true));
    }
}

static void a_change_entirely_inside_a_freeze_is_lost()
{
    StableLevel<bool> l;
    for (int i = 0; i < 9; i++)
    {
        TEST_ASSERT_FALSE(l.update(true, false));
    }
    TEST_ASSERT_FALSE(l.value());
    TEST_ASSERT_FALSE(l.update(true, true));
    TEST_ASSERT_TRUE(l.update(true, true));
}

static void a_baseline_adopts_the_level_with_no_change()
{
    StableLevel<bool> l;
    l.update(false, true);
    l.baseline(true);

    for (int i = 0; i < 40; i++)
    {
        TEST_ASSERT_FALSE_MESSAGE(l.update(true, true), "a baseline generated a change");
    }

    TEST_ASSERT_FALSE(l.update(false, true));
    TEST_ASSERT_TRUE(l.update(false, true));
}

static void a_baseline_breaks_a_pending_run()
{
    StableLevel<bool> l;
    TEST_ASSERT_FALSE(l.update(true, true));
    l.baseline(false);
    TEST_ASSERT_FALSE_MESSAGE(l.update(true, true), "a run survived the baseline");
    TEST_ASSERT_TRUE(l.update(true, true));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(one_sample_is_not_a_change);
    RUN_TEST(two_consecutive_samples_change_it_once);
    RUN_TEST(a_gap_breaks_the_consecutive_pair);
    RUN_TEST(a_two_hundred_and_fifty_millisecond_hold_is_detected_at_10hz);
    RUN_TEST(one_sample_back_does_not_change_it_back);
    RUN_TEST(a_run_toward_one_level_restarts_on_another);
    RUN_TEST(a_pair_containing_an_unbracketed_sample_is_discarded);
    RUN_TEST(a_change_entirely_inside_a_freeze_is_lost);
    RUN_TEST(a_baseline_adopts_the_level_with_no_change);
    RUN_TEST(a_baseline_breaks_a_pending_run);
    return UNITY_END();
}
