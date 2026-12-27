#include <unity.h>

#include "SwitchEvaluator.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint16_t kLow = 1000;
const uint16_t kHigh = 1900;

ControlEvaluator::Config config(uint8_t aux = 1)
{
    ControlEvaluator::Config c;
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
    s.values[ControlSample::kFirstAuxIndex] = aux1;
    s.values[ControlSample::kFirstAuxIndex + 1] = aux2;
    return s;
}

struct Counts
{
    uint32_t enters = 0;
    uint32_t leaves = 0;

    uint32_t total() const { return enters + leaves; }

    Counts &operator+=(const Counts &o)
    {
        enters += o.enters;
        leaves += o.leaves;
        return *this;
    }
};

Counts feed(SwitchEvaluator &e, uint16_t v, int n, uint32_t &t, uint32_t epoch = 1,
            bool valid = true, uint8_t count = 8)
{
    Counts c;
    for (int i = 0; i < n; i++)
    {
        const ControlEvent ev = e.update(sampleOf(v, epoch, valid, 1500, count), t);
        if (ev.kind == ControlEventKind::Enter)
            c.enters++;
        if (ev.kind == ControlEventKind::Leave)
            c.leaves++;
        t += 50;
    }
    return c;
}

void settleOutside(SwitchEvaluator &e, uint32_t &t)
{
    feed(e, kLow, 10, t);
}

} // namespace

static void entering_is_one_enter_and_holding_sends_nothing_more()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts in = feed(e, kHigh, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, in.enters, "holding inside the range repeated the Enter");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, in.leaves, "staying inside the range sent a Leave");
    TEST_ASSERT_TRUE(e.active());
}

static void leaving_is_one_leave_and_staying_out_sends_nothing_more()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);
    feed(e, kHigh, 20, t);

    const Counts out = feed(e, kLow, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, out.leaves, "holding outside the range repeated the Leave");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, out.enters, "staying outside the range sent an Enter");
    TEST_ASSERT_FALSE(e.active());
}

static void each_cycle_is_another_pair()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    Counts c;
    for (int i = 0; i < 3; i++)
    {
        c += feed(e, kHigh, 10, t);
        c += feed(e, kLow, 10, t);
    }
    TEST_ASSERT_EQUAL_UINT32(3, c.enters);
    TEST_ASSERT_EQUAL_UINT32(3, c.leaves);
}

static void one_sample_on_either_side_is_not_an_edge()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    Counts c;
    for (int i = 0; i < 10; i++)
    {
        c += feed(e, kHigh, 1, t);
        c += feed(e, kLow, 1, t);
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                     "a single sample on one side was read as a crossing");
}

static Counts oneSampleExcursion(uint16_t rest, uint16_t away)
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    feed(e, rest, 10, t);

    Counts c = feed(e, away, 1, t);
    c += feed(e, rest, 20, t);
    return c;
}

static void a_one_sample_excursion_in_sends_nothing_on_the_return()
{
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, oneSampleExcursion(kLow, kHigh).total(),
                                     "a one-sample excursion in sent an edge");
}

static void a_one_sample_excursion_out_sends_nothing_on_the_return()
{
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, oneSampleExcursion(kHigh, kLow).total(),
                                     "a one-sample excursion out sent an edge");
}

static void two_samples_on_the_far_side_are_an_edge_each_way()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    TEST_ASSERT_EQUAL_UINT32(1, feed(e, kHigh, 2, t).enters);
    feed(e, kHigh, 10, t);
    TEST_ASSERT_EQUAL_UINT32(1, feed(e, kLow, 2, t).leaves);
    feed(e, kLow, 10, t);
    TEST_ASSERT_EQUAL_UINT32(1, feed(e, kHigh, 2, t).enters);
}

static void a_second_enter_inside_the_minimum_interval_is_discarded_not_deferred()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    feed(e, kHigh, 2, t);
    feed(e, kLow, 2, t);
    const Counts back = feed(e, kHigh, 2, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, back.enters,
                                     "a second Enter inside the press interval was emitted");

    const Counts held = feed(e, kHigh, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, held.enters,
                                     "a discarded Enter was delivered when the interval expired");
}

static void an_on_then_off_inside_the_interval_sends_the_start_and_loses_the_stop()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts in = feed(e, kHigh, 2, t);
    TEST_ASSERT_EQUAL_UINT32(1, in.enters);

    const uint32_t sinceEnter = 100;
    TEST_ASSERT_TRUE(sinceEnter < ControlEvaluator::Config().minIntervalMs);

    const Counts out = feed(e, kLow, 2, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, out.leaves,
                                     "the Leave of a sub-400 ms flick was sent; 7.31 says it is lost");

    const Counts after = feed(e, kLow, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, after.total(),
                                     "the discarded Leave was re-emitted after the interval");
}

static void the_opposite_edge_is_sent_once_the_window_has_passed()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts in = feed(e, kHigh, 10, t);
    TEST_ASSERT_EQUAL_UINT32(1, in.enters);

    const Counts out = feed(e, kLow, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, out.leaves,
                                     "a Leave outside the interval was suppressed");
}

static void a_switch_found_inside_its_range_is_adopted_with_no_command()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;

    const Counts in = feed(e, kHigh, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, in.total(), "the first baseline emitted an edge");
    TEST_ASSERT_TRUE_MESSAGE(e.active(), "the latch was not established from the nominal range");
}

static void the_first_crossing_out_of_an_adopted_range_is_a_real_leave()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    feed(e, kHigh, 20, t);

    const Counts out = feed(e, kLow, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, out.leaves,
                                     "leaving a range the baseline adopted sent nothing");
}

static void an_unqualified_first_sample_establishes_nothing()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;

    feed(e, kHigh, 5, t, 1, false);
    TEST_ASSERT_FALSE_MESSAGE(e.active(), "an invalid sample established the latch");

    const Counts c = feed(e, kLow, 10, t, 1, true);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                     "the first qualified sample after an invalid one emitted an edge");
}

static void every_re_baseline_path_behaves_identically()
{
    const uint16_t inside = kHigh;

    {
        SwitchEvaluator e(config());
        uint32_t t = 0;
        settleOutside(e, t);
        feed(e, inside, 10, t);
        const Counts c = feed(e, inside, 10, t, 2);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "an epoch change emitted an edge");
    }
    {
        SwitchEvaluator e(config());
        uint32_t t = 0;
        settleOutside(e, t);
        feed(e, inside, 10, t);
        e.configure(config());
        const Counts c = feed(e, inside, 10, t);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "configure() emitted an edge");
    }
    {
        SwitchEvaluator e(config());
        uint32_t t = 0;
        settleOutside(e, t);
        feed(e, inside, 10, t);
        e.rebaseline();
        const Counts c = feed(e, inside, 10, t);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "rebaseline() emitted an edge");
    }
}

static void a_pending_edge_does_not_cross_an_epoch()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    feed(e, kHigh, 1, t);
    const Counts c = feed(e, kHigh, 10, t, 2);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                     "a half-qualified edge survived a re-baseline");
}

static void a_range_change_re_baselines_from_the_new_nominal_range()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);
    TEST_ASSERT_FALSE(e.active());

    ControlEvaluator::Config c = config();
    c.range = {900, 1100};
    e.configure(c);

    const Counts after = feed(e, kLow, 10, t);
    TEST_ASSERT_TRUE_MESSAGE(e.active(), "the latch was not re-established from the new range");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, after.total(),
                                     "moving the range onto the switch emitted an edge");
}

static void the_band_is_crossed_on_the_way_in_and_on_the_way_out()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts edge = feed(e, 1705, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, edge.total(), "the range was entered inside the band");
    TEST_ASSERT_FALSE(e.active());

    feed(e, 1710, 10, t);
    TEST_ASSERT_TRUE(e.active());

    const Counts back = feed(e, 1695, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, back.leaves, "the range was left inside the band");
    TEST_ASSERT_TRUE(e.active());

    const Counts gone = feed(e, 1689, 10, t);
    TEST_ASSERT_EQUAL_UINT32(1, gone.leaves);
    TEST_ASSERT_FALSE(e.active());
}

static void a_freeze_acts_on_no_transition_and_loses_the_edge()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts frozen = feed(e, kHigh, 10, t, 1, false);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, frozen.total(),
                                     "an AUX transition was acted on while RC data was invalid");

    const Counts recovered = feed(e, kHigh, 10, t, 2);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, recovered.total(),
                                     "an edge made during a freeze was delivered on recovery");
    TEST_ASSERT_TRUE(e.active());
}

static void an_invalid_sample_breaks_the_two_sample_run_on_either_edge()
{
    {
        SwitchEvaluator e(config());
        uint32_t t = 0;
        settleOutside(e, t);

        Counts c = feed(e, kHigh, 1, t);
        const Counts bad = feed(e, kHigh, 1, t, 1, false);
        c.enters += bad.enters;
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.enters,
                                         "an invalid sample counted as the second ACTIVE sample");
    }
    {
        SwitchEvaluator e(config());
        uint32_t t = 0;
        settleOutside(e, t);
        feed(e, kHigh, 10, t);

        Counts c = feed(e, kLow, 1, t);
        const Counts bad = feed(e, kLow, 1, t, 1, false);
        c.leaves += bad.leaves;
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.leaves,
                                         "an invalid sample counted as the second INACTIVE sample");
    }
}

static void a_frame_that_does_not_carry_the_channel_moves_nothing()
{
    SwitchEvaluator e(config(8));
    uint32_t t = 0;

    const Counts c = feed(e, kHigh, 20, t, 1, true, 8);

    TEST_ASSERT_EQUAL_UINT32(0, c.total());
    TEST_ASSERT_FALSE_MESSAGE(e.active(),
                              "a channel the frame does not carry was read as active");
}

static void a_switch_held_full_high_enters_a_range_that_ends_on_the_ceiling()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts in = feed(e, 2115, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, in.enters, "a full-high switch never entered its range");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, in.leaves, "holding full high sent a Leave");
    TEST_ASSERT_TRUE(e.active());

    const Counts out = feed(e, kLow, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, out.leaves, "a full-high switch never left its range");
    TEST_ASSERT_FALSE(e.active());
}

static void movement_beyond_the_ceiling_is_not_a_crossing()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    Counts c;
    c += feed(e, 2115, 4, t);
    const uint16_t drift[4] = {2200, 2101, 2400, 2115};
    for (uint8_t i = 0; i < 4; i++)
        c += feed(e, drift[i], 4, t);

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c.enters, "drift above the ceiling repeated the Enter");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.leaves, "drift above the ceiling left the range");
}

static void a_switch_already_full_high_is_adopted_with_no_command()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;

    const Counts c = feed(e, 2115, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "adoption above the axis commanded something");
    TEST_ASSERT_TRUE_MESSAGE(e.active(), "a switch resting above the axis adopted as outside");

    const Counts out = feed(e, kLow, 20, t);
    TEST_ASSERT_EQUAL_UINT32(1, out.leaves);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(entering_is_one_enter_and_holding_sends_nothing_more);
    RUN_TEST(leaving_is_one_leave_and_staying_out_sends_nothing_more);
    RUN_TEST(each_cycle_is_another_pair);
    RUN_TEST(one_sample_on_either_side_is_not_an_edge);
    RUN_TEST(a_one_sample_excursion_in_sends_nothing_on_the_return);
    RUN_TEST(a_one_sample_excursion_out_sends_nothing_on_the_return);
    RUN_TEST(two_samples_on_the_far_side_are_an_edge_each_way);
    RUN_TEST(a_second_enter_inside_the_minimum_interval_is_discarded_not_deferred);
    RUN_TEST(an_on_then_off_inside_the_interval_sends_the_start_and_loses_the_stop);
    RUN_TEST(the_opposite_edge_is_sent_once_the_window_has_passed);
    RUN_TEST(a_switch_found_inside_its_range_is_adopted_with_no_command);
    RUN_TEST(the_first_crossing_out_of_an_adopted_range_is_a_real_leave);
    RUN_TEST(an_unqualified_first_sample_establishes_nothing);
    RUN_TEST(every_re_baseline_path_behaves_identically);
    RUN_TEST(a_pending_edge_does_not_cross_an_epoch);
    RUN_TEST(a_range_change_re_baselines_from_the_new_nominal_range);
    RUN_TEST(the_band_is_crossed_on_the_way_in_and_on_the_way_out);
    RUN_TEST(a_freeze_acts_on_no_transition_and_loses_the_edge);
    RUN_TEST(an_invalid_sample_breaks_the_two_sample_run_on_either_edge);
    RUN_TEST(a_frame_that_does_not_carry_the_channel_moves_nothing);
    RUN_TEST(a_switch_held_full_high_enters_a_range_that_ends_on_the_ceiling);
    RUN_TEST(movement_beyond_the_ceiling_is_not_a_crossing);
    RUN_TEST(a_switch_already_full_high_is_adopted_with_no_command);
    return UNITY_END();
}
