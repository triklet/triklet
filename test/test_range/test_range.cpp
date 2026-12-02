// ControlSample and RangeEvaluator: only AUX channels are read, the response
// length decides how many there are, the range is a Schmitt trigger at +-10 us
// that applies to the evaluator alone (the stored range stays what the user
// entered), the minimum width and separation, the latch initialised from the
// nominal stored range, and the fixed 900-2100 us axis.

#include <unity.h>

#include "ControlSample.h"
#include "RangeEvaluator.h"

void setUp() {}
void tearDown() {}

// ---- ControlSample: AUX numbering, and the frame's own length --------------

static void aux_numbering_starts_at_the_fifth_channel()
{
    ControlSample s;
    s.count = 8;
    for (uint8_t i = 0; i < 8; i++)
    {
        s.values[i] = (uint16_t)(1000 + i);
    }

    uint16_t v = 0;
    TEST_ASSERT_TRUE(s.aux(1, v));
    TEST_ASSERT_EQUAL_UINT16(1004, v); // AUX1 is channel 5, index 4
    TEST_ASSERT_TRUE(s.aux(4, v));
    TEST_ASSERT_EQUAL_UINT16(1007, v);

    // AUX0 does not exist; channels 1-4 are out of scope for control mapping.
    TEST_ASSERT_FALSE(s.aux(0, v));
}

static void a_short_frame_refuses_channels_it_does_not_carry()
{
    // An 8-channel receiver must not be read past. A fixed count is
    // justified by neither implementation.
    ControlSample s;
    s.count = 8;
    s.values[7] = 1500;

    uint16_t v = 0;
    TEST_ASSERT_TRUE(s.aux(4, v));  // channel 8
    TEST_ASSERT_FALSE(s.aux(5, v)); // channel 9 is not in this frame
    TEST_ASSERT_FALSE(s.aux(12, v));
}

// ---- RangeEvaluator: the hysteresis ---------------------------------------

static void the_evaluator_is_a_schmitt_trigger_at_plus_minus_ten()
{
    // Enters at min+10 / max-10, leaves at min-10 / max+10.
    RangeEvaluator e({1600, 2000});
    e.baseline(1000);
    TEST_ASSERT_FALSE(e.active());

    TEST_ASSERT_FALSE(e.update(1609)); // one below the entry threshold
    TEST_ASSERT_TRUE(e.update(1610));  // entry

    // Now active, it holds until below min-10.
    TEST_ASSERT_TRUE(e.update(1600));
    TEST_ASSERT_TRUE(e.update(1591));
    TEST_ASSERT_TRUE(e.update(1590));
    TEST_ASSERT_FALSE(e.update(1589)); // exit
}

static void the_upper_boundary_has_the_same_hysteresis()
{
    RangeEvaluator e({1600, 2000});
    e.baseline(1800);
    TEST_ASSERT_TRUE(e.active());

    TEST_ASSERT_TRUE(e.update(2010));
    TEST_ASSERT_FALSE(e.update(2011));

    // Re-entry needs max-10, not max.
    TEST_ASSERT_FALSE(e.update(2000));
    TEST_ASSERT_TRUE(e.update(1990));
}

// ---- RangeEvaluator: latch initialisation ---------------------------------

static void the_latch_initialises_from_the_nominal_range()
{
    // A first sample inside the hysteresis band has no defined result under
    // the entry and exit thresholds alone, so the baseline uses the STORED
    // range.
    RangeEvaluator inside({1600, 2000});
    inside.baseline(1605); // between min-10 and min+10
    TEST_ASSERT_TRUE_MESSAGE(inside.active(),
                             "1605 is inside the nominal range, so the latch must start active");

    RangeEvaluator outside({1600, 2000});
    outside.baseline(1595); // also inside the band, but below min
    TEST_ASSERT_FALSE_MESSAGE(outside.active(),
                              "1595 is outside the nominal range, so the latch must start released");

    // Boundaries are inclusive: min <= value <= max.
    RangeEvaluator lo({1600, 2000});
    lo.baseline(1600);
    TEST_ASSERT_TRUE(lo.active());
    RangeEvaluator hi({1600, 2000});
    hi.baseline(2000);
    TEST_ASSERT_TRUE(hi.active());
}

static void hysteresis_applies_normally_after_the_baseline()
{
    RangeEvaluator e({1600, 2000});
    e.baseline(1605);
    TEST_ASSERT_TRUE(e.active());

    // Having started active at 1605, it now leaves only below min-10.
    TEST_ASSERT_TRUE(e.update(1595));
    TEST_ASSERT_FALSE(e.update(1580));
}

// ---- RangeEvaluator: minimum width and separation -------------------------

static void setup_rejects_a_range_narrower_than_four_hysteresis()
{
    TEST_ASSERT_FALSE(RangeEvaluator::widthIsAcceptable({1600, 1639})); // 39 us
    TEST_ASSERT_TRUE(RangeEvaluator::widthIsAcceptable({1600, 1640}));  // 40 us
    TEST_ASSERT_TRUE(RangeEvaluator::widthIsAcceptable({1600, 2000}));

    // The threshold tracks the configured hysteresis, not the literal 40.
    TEST_ASSERT_FALSE(RangeEvaluator::widthIsAcceptable({1600, 1679}, 20));
    TEST_ASSERT_TRUE(RangeEvaluator::widthIsAcceptable({1600, 1680}, 20));
}

static void setup_rejects_two_ranges_whose_boundaries_are_too_close()
{
    const Range a = {1000, 1200};

    // 19 us between a.max and b.min, under the 2 x hysteresis floor.
    TEST_ASSERT_FALSE(RangeEvaluator::separationIsAcceptable(a, {1219, 1400}));
    TEST_ASSERT_TRUE(RangeEvaluator::separationIsAcceptable(a, {1220, 1400}));

    // Order must not matter.
    TEST_ASSERT_FALSE(RangeEvaluator::separationIsAcceptable({1219, 1400}, a));
}

// ---- the fixed 900-2100 us axis, and the limits it opens ------------------

static void a_value_beyond_the_axis_is_evaluated_at_the_limit()
{
    TEST_ASSERT_EQUAL_UINT16(900, RangeEvaluator::evaluatedAt(700));
    TEST_ASSERT_EQUAL_UINT16(900, RangeEvaluator::evaluatedAt(899));
    TEST_ASSERT_EQUAL_UINT16(900, RangeEvaluator::evaluatedAt(900));
    TEST_ASSERT_EQUAL_UINT16(1500, RangeEvaluator::evaluatedAt(1500));
    TEST_ASSERT_EQUAL_UINT16(2100, RangeEvaluator::evaluatedAt(2100));
    TEST_ASSERT_EQUAL_UINT16(2100, RangeEvaluator::evaluatedAt(2101));
    TEST_ASSERT_EQUAL_UINT16(2100, RangeEvaluator::evaluatedAt(2400));
}

// The hazard the fixed axis exists to remove. A switch held full high reports
// above the axis, and a range drawn to the top of the axis is the obvious
// range to draw; without evaluating at the limit that pair could never latch.
static void a_control_resting_above_the_axis_enters_a_range_ending_at_the_top()
{
    RangeEvaluator r({1700, 2100});
    r.baseline(1000);
    TEST_ASSERT_FALSE(r.active());

    // 2115 us: a stock full-high AUX under the default validity window.
    TEST_ASSERT_TRUE_MESSAGE(r.update(2115), "a full-high switch never entered its range");
    TEST_ASSERT_TRUE_MESSAGE(r.update(2100), "the value AT the limit did not hold the range");

    // It still leaves on the lower edge, which is not on a limit and keeps its
    // hysteresis: 1695 is inside the leave band, 1689 is past it.
    TEST_ASSERT_TRUE(r.update(1695));
    TEST_ASSERT_FALSE_MESSAGE(r.update(1689), "the lower edge stopped applying hysteresis");
}

static void a_control_resting_below_the_axis_enters_a_range_starting_at_the_bottom()
{
    RangeEvaluator r({900, 1200});
    r.baseline(1500);
    TEST_ASSERT_FALSE(r.active());

    TEST_ASSERT_TRUE_MESSAGE(r.update(750), "a full-low switch never entered its range");
    TEST_ASSERT_TRUE_MESSAGE(r.update(900), "the value AT the limit did not hold the range");

    TEST_ASSERT_TRUE(r.update(1205));
    TEST_ASSERT_FALSE_MESSAGE(r.update(1211), "the upper edge stopped applying hysteresis");
}

// The open side is open in both directions: a range ending on the ceiling is
// never left across it, because there is nothing above it to leave towards.
static void a_range_on_a_limit_is_never_left_across_that_limit()
{
    RangeEvaluator hi({1700, 2100});
    hi.baseline(2000);
    TEST_ASSERT_TRUE(hi.active());
    TEST_ASSERT_TRUE_MESSAGE(hi.update(2400), "a range on the ceiling was left upwards");

    RangeEvaluator lo({900, 1200});
    lo.baseline(1000);
    TEST_ASSERT_TRUE(lo.active());
    TEST_ASSERT_TRUE_MESSAGE(lo.update(600), "a range on the floor was left downwards");
}

// A range clear of both limits keeps the +-10 us hysteresis exactly: the fixed
// axis changes the edges that rest ON a limit, and nothing else.
static void a_range_clear_of_the_limits_is_unchanged()
{
    RangeEvaluator r({1400, 1600});
    r.baseline(1000);
    TEST_ASSERT_FALSE(r.update(1405)); // inside the enter band, not yet in
    TEST_ASSERT_TRUE(r.update(1410));
    TEST_ASSERT_TRUE(r.update(1605)); // inside the leave band, still in
    TEST_ASSERT_FALSE(r.update(1611));
}

// The baseline decides on the evaluated value too, so a control ALREADY resting
// beyond a limit is adopted INSIDE its range and commands nothing, rather than
// being adopted outside and firing on the next sample.
static void the_baseline_is_taken_on_the_evaluated_value()
{
    RangeEvaluator hi({1700, 2100});
    hi.baseline(2115);
    TEST_ASSERT_TRUE_MESSAGE(hi.active(), "a control resting above the axis baselined outside");

    RangeEvaluator lo({900, 1200});
    lo.baseline(860);
    TEST_ASSERT_TRUE_MESSAGE(lo.active(), "a control resting below the axis baselined outside");
}

// Setup's monitor shows what the runtime path decides, made a test rather than
// a promise: the thresholds the live control monitor is handed are the ones
// update() decides on. The axis is swept up and back down and the latch is
// required to move exactly where the published Thresholds say it moves -- for
// a range clear of both limits, one resting on the ceiling, and a Selector's
// one-sided edge.
//
// It reads as a tautology only while update() is written in terms of
// thresholdsOf(). That is the property being pinned: an update() that grew
// arithmetic of its own would fail here -- the monitor would then show a
// separate approximation of the runtime behaviour.
static void the_published_thresholds_are_the_ones_update_decides_on()
{
    const Range cases[3] = {{1400, 1600}, {1700, 2100}, {1500, 0xFFFF}};
    for (uint8_t c = 0; c < 3; c++)
    {
        RangeEvaluator r(cases[c]);
        const RangeEvaluator::Thresholds t = r.thresholds();

        r.baseline(RangeEvaluator::kAxisMinUs);
        bool expect = r.active();

        for (uint8_t pass = 0; pass < 2; pass++)
        {
            for (uint32_t i = RangeEvaluator::kAxisMinUs; i <= RangeEvaluator::kAxisMaxUs; i++)
            {
                // Up, then back down, so both crossings of every threshold run.
                const uint32_t v = pass == 0
                                       ? i
                                       : (uint32_t)(RangeEvaluator::kAxisMaxUs -
                                                    (i - RangeEvaluator::kAxisMinUs));

                if (expect)
                {
                    if (v < t.leaveUnder || v > t.leaveOver)
                        expect = false;
                }
                else
                {
                    if (v >= t.enterFrom && v <= t.enterTo)
                        expect = true;
                }

                TEST_ASSERT_EQUAL_MESSAGE(
                    expect, r.update((uint16_t)v),
                    "the latch moved where the published thresholds say it does not");
            }
        }
    }
}

// The fixed axis's open side, as the monitor has to render it: not a threshold
// four billion microseconds away, but a side that is not a test at all.
static void an_edge_on_a_limit_is_published_as_an_open_side()
{
    const RangeEvaluator::Thresholds hi = RangeEvaluator::thresholdsOf({1700, 2100});
    TEST_ASSERT_EQUAL_UINT32(1710u, hi.enterFrom);
    TEST_ASSERT_EQUAL_UINT32(1690u, hi.leaveUnder);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(RangeEvaluator::kOpen, hi.enterTo,
                                     "a range drawn to the ceiling reported a top to enter below");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(RangeEvaluator::kOpen, hi.leaveOver,
                                     "a range drawn to the ceiling reported a top to leave above");

    const RangeEvaluator::Thresholds lo = RangeEvaluator::thresholdsOf({900, 1200});
    TEST_ASSERT_EQUAL_UINT32(1190u, lo.enterTo);
    TEST_ASSERT_EQUAL_UINT32(1210u, lo.leaveOver);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0u, lo.enterFrom, "a range drawn to the floor reported a bottom");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0u, lo.leaveUnder, "a range drawn to the floor reported a bottom");
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(aux_numbering_starts_at_the_fifth_channel);
    RUN_TEST(a_short_frame_refuses_channels_it_does_not_carry);
    RUN_TEST(the_evaluator_is_a_schmitt_trigger_at_plus_minus_ten);
    RUN_TEST(the_upper_boundary_has_the_same_hysteresis);
    RUN_TEST(the_latch_initialises_from_the_nominal_range);
    RUN_TEST(hysteresis_applies_normally_after_the_baseline);
    RUN_TEST(setup_rejects_a_range_narrower_than_four_hysteresis);
    RUN_TEST(setup_rejects_two_ranges_whose_boundaries_are_too_close);
    RUN_TEST(a_value_beyond_the_axis_is_evaluated_at_the_limit);
    RUN_TEST(a_control_resting_above_the_axis_enters_a_range_ending_at_the_top);
    RUN_TEST(a_control_resting_below_the_axis_enters_a_range_starting_at_the_bottom);
    RUN_TEST(a_range_on_a_limit_is_never_left_across_that_limit);
    RUN_TEST(a_range_clear_of_the_limits_is_unchanged);
    RUN_TEST(the_baseline_is_taken_on_the_evaluated_value);
    RUN_TEST(the_published_thresholds_are_the_ones_update_decides_on);
    RUN_TEST(an_edge_on_a_limit_is_published_as_an_open_side);
    return UNITY_END();
}
