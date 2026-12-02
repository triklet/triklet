// The Trigger, the one-press primitive over one assigned control: its latch
// initialised from the nominal stored range, the freeze while RX data is
// invalid, and the re-baseline (no press) on every path.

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
    c.aux = aux; // AUX1 is channel 5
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

// Feeds n samples and counts the presses. The clock advances 50 ms per sample,
// 20 Hz, so the 400 ms minimum interval between presses is eight samples.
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

// ---- one press per entry, on two consecutive samples ---------------------

static void entering_the_range_is_one_press_and_holding_does_not_repeat()
{
    ControlPolicy p(config());
    uint32_t t = 0;

    TEST_ASSERT_EQUAL_UINT32(0, feed(p, kLow, 3, t));
    TEST_ASSERT_FALSE(p.active());

    // The second consecutive ACTIVE sample is the press, and the
    // twenty after it are not.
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
        presses += feed(p, kLow, 8, t); // clear of the minimum interval
    }
    TEST_ASSERT_EQUAL_UINT32(5, presses);
}

static void a_press_inside_the_minimum_interval_is_discarded_not_deferred()
{
    // The minimum interval plumbed through the policy: two entries 100 ms
    // apart are one press, and the second is never delivered late.
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    uint32_t presses = feed(p, kHigh, 2, t);
    presses += feed(p, kLow, 1, t);
    presses += feed(p, kHigh, 2, t);
    TEST_ASSERT_EQUAL_UINT32(1, presses);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 20, t),
                                     "a discarded press was delivered later");
}

// The minimum interval spaces COMMANDS from one control, and leaving a
// Trigger's range is not one: it is the re-arm that makes the next press
// possible. So the leave must NOT spend the interval's window -- a press that
// follows it closely is a real press, however recent the crossing out was.
//
// This is the case that holds the Trigger apart from the Switch and the
// Selector, which share the same machine (EdgePairEvaluator) but whose two
// crossings are both commands and do spend the window. The press below is more
// than 400 ms after the previous PRESS and only 100 ms after the LEAVE, so it
// can only be refused on the leave's account -- which is what makes it fail if
// the shared machine ever starts charging the re-arm.
static void leaving_the_range_does_not_spend_the_minimum_interval()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    TEST_ASSERT_EQUAL_UINT32(1, feed(p, kHigh, 2, t));
    feed(p, kHigh, 20, t); // held, so the next press is clear of this one
    feed(p, kLow, 2, t);   // the re-arm, 100 ms before the entry below

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, feed(p, kHigh, 2, t),
                                     "leaving the range consumed the press interval and suppressed a real press");
}

// ---- the first qualified sample is a baseline, on every path ---------------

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
    // The baseline is the first QUALIFIED sample. An invalid sample sitting
    // outside the range must not become the baseline that a valid one inside
    // it then reads as an edge.
    ControlPolicy p(config());
    uint32_t t = 0;

    TEST_ASSERT_EQUAL_UINT32(0, feed(p, kLow, 5, t, 0, false));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t),
                                     "an unqualified sample served as the baseline");
    TEST_ASSERT_TRUE(p.active());
}

static void every_re_baseline_path_behaves_identically()
{
    // Startup, RX-loss recovery, bridge reboot, FC reboot and a confirmed
    // assignment all arrive as a new epoch. Driving several through the same
    // assertion is what stops them being implemented as several.
    for (uint32_t epoch = 2; epoch <= 5; epoch++)
    {
        ControlPolicy p(config());
        uint32_t t = 0;
        feed(p, kLow, 2, t);

        // The new epoch opens with the switch already up: reconcile, no edge.
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t, epoch),
                                         "a re-baseline inside the range generated a press");
        TEST_ASSERT_TRUE(p.active());

        // And the primitive works again afterwards.
        feed(p, kLow, 8, t, epoch);
        TEST_ASSERT_EQUAL_UINT32(1, feed(p, kHigh, 2, t, epoch));
    }
}

static void a_pending_edge_does_not_cross_an_epoch()
{
    // One ACTIVE sample, then a re-qualification with the switch still up: the
    // second sample belongs to a new stream and is a baseline, not the
    // second of the two consecutive samples a press needs.
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    TEST_ASSERT_EQUAL_UINT32(0, feed(p, kHigh, 1, t, 1));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t, 2),
                                     "a two-sample press spanned a qualification discontinuity");
}

// ---- two re-baseline paths that are not epochs: Save Changes, Load Config --

static void reconfiguring_re_baselines_without_a_press()
{
    ControlPolicy p(config(1));
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    // Save Changes moves this control to AUX2, which is sitting at 1900. The
    // samples keep their epoch: nothing below the seam changed.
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

    // Leaving and re-entering on the NEW channel is a press; the old channel
    // is no longer read.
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
    // Load Config narrows the range so that the held position falls outside
    // it. The next sample reconciles to inactive, and nothing fires until the
    // switch actually enters the new range.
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

// ---- the latch is established from the nominal range -----------------------

static void a_first_sample_inside_the_hysteresis_band_has_a_defined_result()
{
    // Range 1700..2100, hysteresis 10: entry at 1710, exit at 1690. A baseline
    // at 1705 is inside the NOMINAL range, so the latch opens active and no
    // later in-range sample is an edge.
    ControlPolicy inside(config());
    uint32_t t = 0;
    TEST_ASSERT_EQUAL_UINT32(0, feed(inside, 1705, 5, t));
    TEST_ASSERT_TRUE_MESSAGE(inside.active(),
                             "a baseline inside the nominal range was not active");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(inside, 1750, 5, t),
                                     "moving deeper into a range the latch already held was a press");

    // 1695 is outside the nominal range: inactive, and 1705 -- inside the
    // nominal range but below the hysteresis entry threshold -- does not enter.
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

// ---- the freeze: a press while RX data is invalid is lost, never queued ----

static void a_freeze_acts_on_no_transition_and_loses_the_press()
{
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    // The switch goes up while the samples are invalid: no press, then or later.
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t, 1, false),
                                     "an AUX transition was acted on while RC data was invalid");

    // Recovery arrives as a new epoch with the switch still up: a baseline.
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, feed(p, kHigh, 10, t, 2),
                                     "a press made during a freeze was delivered on recovery");
    TEST_ASSERT_TRUE(p.active());
}

static void an_invalid_sample_breaks_the_two_sample_run()
{
    // Both of the two consecutive samples must have passed their own bracket.
    ControlPolicy p(config());
    uint32_t t = 0;
    feed(p, kLow, 2, t);

    uint32_t presses = feed(p, kHigh, 1, t);
    presses += feed(p, kHigh, 1, t, 1, false);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, presses,
                                     "an invalid sample counted as the second ACTIVE sample");
}

// ---- a frame too short for the channel -------------------------------------

static void a_frame_that_does_not_carry_the_channel_moves_nothing()
{
    ControlPolicy p(config(8)); // channel 12, on an 8-channel receiver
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
