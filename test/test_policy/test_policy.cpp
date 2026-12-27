#include <unity.h>

#include "ControlPolicy.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint16_t kLow = 1000;
const uint16_t kHigh = 1900;

ControlPolicy::Config config(uint8_t aux = 1)
{
    ControlPolicy::Config c;
    c.aux = aux;
    c.range = {1700, 2100};
    return c;
}

ControlSample sampleOf(uint16_t aux1, uint32_t epoch = 1, bool valid = true,
                       uint16_t aux2 = 1500, uint8_t count = 8)
{
    ControlSample s;
    s.count = count;
    s.valid = valid;
    s.epoch = epoch;
    for (uint8_t i = 0; i < ControlSample::kMaxChannels; i++)
    {
        s.values[i] = 1500;
    }
    s.values[4] = aux1;
    s.values[5] = aux2;
    return s;
}

uint32_t feed(ControlPolicy &p, uint16_t v, int n, uint32_t &t, uint32_t epoch = 1,
              bool valid = true)
{
    uint32_t presses = 0;
    for (int i = 0; i < n; i++)
    {
        if (p.update(sampleOf(v, epoch, valid), t).kind == ControlEventKind::Press)
            presses++;
        t += 50;
    }
    return presses;
}

} // namespace

static void entering_the_range_is_one_press_and_holding_does_not_repeat()
{
    ControlPolicy p(config());
    uint32_t t = 0;

    TEST_ASSERT_EQUAL_UINT32(0, feed(p, kLow, 3, t));
    TEST_ASSERT_FALSE(p.active());

    TEST_ASSERT_EQUAL_UINT32(1, feed(p, kHigh, 2, t));
    TEST_ASSERT_TRUE(p.active());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 20, t),
                                     "holding the range repeated the press");
}

static void leaving_the_range_is_not_an_event()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);
    TEST_ASSERT_EQUAL_UINT32(1, feed(p, kHigh, 2, t));

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kLow, 20, t),
                                     "leaving the range was an event");
    TEST_ASSERT_FALSE(p.active());
}

static void each_re_entry_is_another_press()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    uint32_t presses = 0;
    for (int i = 0; i < 5; i++)
    {
        presses += feed(p, kHigh, 2, t);
        presses += feed(p, kLow, 8, t);
    }
    TEST_ASSERT_EQUAL_UINT32(5, presses);
}

static void a_press_inside_the_minimum_interval_is_discarded_not_deferred()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    uint32_t presses = feed(p, kHigh, 2, t);
    presses += feed(p, kLow, 2, t);
    presses += feed(p, kHigh, 2, t);
    TEST_ASSERT_EQUAL_UINT32(1, presses);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 20, t),
                                     "a discarded press was delivered later");
}

static void a_one_sample_dip_while_held_is_not_a_second_press()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);
    TEST_ASSERT_EQUAL_UINT32(1, feed(p, kHigh, 2, t));
    feed(p, kHigh, 20, t);

    uint32_t presses = 0;
    for (int i = 0; i < 5; i++)
    {
        presses += feed(p, kLow, 1, t);
        presses += feed(p, kHigh, 10, t);
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, presses, "a one-sample dip re-armed a held Trigger");
}

static void a_two_sample_release_re_arms()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);
    TEST_ASSERT_EQUAL_UINT32(1, feed(p, kHigh, 2, t));
    feed(p, kHigh, 20, t);

    feed(p, kLow, 2, t);
    TEST_ASSERT_EQUAL_UINT32(1, feed(p, kHigh, 2, t));
}

static void leaving_the_range_does_not_spend_the_minimum_interval()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    TEST_ASSERT_EQUAL_UINT32(1, feed(p, kHigh, 2, t));
    feed(p, kHigh, 20, t);
    feed(p, kLow, 2, t);

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, feed(p, kHigh, 2, t),
                                     "leaving the range consumed the press interval and suppressed a real press");
}

static void the_first_qualified_sample_inside_the_range_is_not_a_press()
{
    ControlPolicy p(config());
    uint32_t t = 0;

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 20, t),
                                     "the first qualified sample generated a press");
    TEST_ASSERT_TRUE_MESSAGE(p.active(), "the baseline did not adopt the current position");
}

static void an_unqualified_first_sample_establishes_nothing()
{
    ControlPolicy p(config());
    uint32_t t = 0;

    TEST_ASSERT_EQUAL_UINT32(0, feed(p, kLow, 5, t, 0, false));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t),
                                     "an unqualified sample served as the baseline");
    TEST_ASSERT_TRUE(p.active());
}

static void every_re_baseline_path_behaves_identically()
{
    for (uint32_t epoch = 2; epoch <= 5; epoch++)
    {
        ControlPolicy p(config());
        uint32_t t = 0;
        feed(p, kLow, 2, t);

        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t, epoch),
                                         "a re-baseline inside the range generated a press");
        TEST_ASSERT_TRUE(p.active());

        feed(p, kLow, 8, t, epoch);
        TEST_ASSERT_EQUAL_UINT32(1, feed(p, kHigh, 2, t, epoch));
    }
}

static void a_pending_edge_does_not_cross_an_epoch()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    TEST_ASSERT_EQUAL_UINT32(0, feed(p, kHigh, 1, t, 1));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t, 2),
                                     "a two-sample press spanned a qualification discontinuity");
}

static void reconfiguring_re_baselines_without_a_press()
{
    ControlPolicy p(config(1));
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    ControlPolicy::Config c = config(2);
    p.configure(c);

    uint32_t presses = 0;
    for (int i = 0; i < 10; i++)
    {
        if (p.update(sampleOf(kLow, 1, true, kHigh), t).kind == ControlEventKind::Press)
            presses++;
        t += 50;
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, presses,
                                     "applying a control change generated a press from the current position");
    TEST_ASSERT_TRUE(p.active());

    for (int i = 0; i < 8; i++)
    {
        p.update(sampleOf(kHigh, 1, true, kLow), t);
        t += 50;
    }
    for (int i = 0; i < 2; i++)
    {
        if (p.update(sampleOf(kHigh, 1, true, kHigh), t).kind == ControlEventKind::Press)
            presses++;
        t += 50;
    }
    TEST_ASSERT_EQUAL_UINT32(1, presses);
}

static void a_range_change_re_baselines_from_the_new_nominal_range()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    TEST_ASSERT_EQUAL_UINT32(0, feed(p, kHigh, 3, t));
    TEST_ASSERT_TRUE(p.active());

    ControlPolicy::Config c = config();
    c.range = {1950, 2100};
    p.configure(c);

    TEST_ASSERT_EQUAL_UINT32(0, feed(p, kHigh, 5, t));
    TEST_ASSERT_FALSE(p.active());
    TEST_ASSERT_EQUAL_UINT32(1, feed(p, 2000, 2, t));
}

static void a_first_sample_inside_the_hysteresis_band_has_a_defined_result()
{
    ControlPolicy inside(config());
    uint32_t t = 0;
    TEST_ASSERT_EQUAL_UINT32(0, feed(inside, 1705, 5, t));
    TEST_ASSERT_TRUE_MESSAGE(inside.active(),
                             "a baseline inside the nominal range was not active");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(inside, 1750, 5, t),
                                     "moving deeper into a range the latch already held was a press");

    ControlPolicy outside(config());
    t = 0;
    TEST_ASSERT_EQUAL_UINT32(0, feed(outside, 1695, 5, t));
    TEST_ASSERT_FALSE_MESSAGE(outside.active(),
                              "a baseline outside the nominal range was active");
    TEST_ASSERT_EQUAL_UINT32(0, feed(outside, 1705, 5, t));
    TEST_ASSERT_FALSE(outside.active());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, feed(outside, 1715, 2, t),
                                     "crossing the entry threshold was not a press");
}

static void a_freeze_acts_on_no_transition_and_loses_the_press()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t, 1, false),
                                     "an AUX transition was acted on while RC data was invalid");

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t, 2),
                                     "a press made during a freeze was delivered on recovery");
    TEST_ASSERT_TRUE(p.active());
}

static void an_invalid_sample_breaks_the_two_sample_run()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    uint32_t presses = feed(p, kHigh, 1, t);
    presses += feed(p, kHigh, 1, t, 1, false);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, presses,
                                     "an invalid sample counted as the second ACTIVE sample");
}

static void a_frame_that_does_not_carry_the_channel_moves_nothing()
{
    ControlPolicy p(config(8));
    uint32_t t = 0;

    uint32_t presses = 0;
    for (int i = 0; i < 20; i++)
    {
        if (p.update(sampleOf(kHigh, 1, true, kHigh, 8), t).kind == ControlEventKind::Press)
            presses++;
        t += 50;
    }
    TEST_ASSERT_EQUAL_UINT32(0, presses);
    TEST_ASSERT_FALSE_MESSAGE(p.active(),
                              "a channel the frame does not carry was read as active");
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(entering_the_range_is_one_press_and_holding_does_not_repeat);
    RUN_TEST(leaving_the_range_is_not_an_event);
    RUN_TEST(each_re_entry_is_another_press);
    RUN_TEST(a_press_inside_the_minimum_interval_is_discarded_not_deferred);
    RUN_TEST(leaving_the_range_does_not_spend_the_minimum_interval);
    RUN_TEST(a_one_sample_dip_while_held_is_not_a_second_press);
    RUN_TEST(a_two_sample_release_re_arms);
    RUN_TEST(the_first_qualified_sample_inside_the_range_is_not_a_press);
    RUN_TEST(an_unqualified_first_sample_establishes_nothing);
    RUN_TEST(every_re_baseline_path_behaves_identically);
    RUN_TEST(a_pending_edge_does_not_cross_an_epoch);
    RUN_TEST(reconfiguring_re_baselines_without_a_press);
    RUN_TEST(a_range_change_re_baselines_from_the_new_nominal_range);
    RUN_TEST(a_first_sample_inside_the_hysteresis_band_has_a_defined_result);
    RUN_TEST(a_freeze_acts_on_no_transition_and_loses_the_press);
    RUN_TEST(an_invalid_sample_breaks_the_two_sample_run);
    RUN_TEST(a_frame_that_does_not_carry_the_channel_moves_nothing);
    return UNITY_END();
}
