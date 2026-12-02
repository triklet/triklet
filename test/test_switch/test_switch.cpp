// The maintained Switch as an EDGE PAIR over one range: two consecutive
// samples and the minimum interval between presses on both of its edges, the
// latch initialised from the nominal stored range, the freeze while RX data is
// invalid, and the re-baseline (no press) on every path. Written as the
// difference from the Trigger wherever there is one (test_policy holds that
// side).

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

// Feeds n samples and counts each edge. The clock advances 50 ms per sample,
// 20 Hz, so the 400 ms minimum interval between presses is eight samples.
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

// Settles the evaluator outside the range with the baseline taken and the
// interval already spent, so a test starts from a known armed state.
void settleOutside(SwitchEvaluator &e, uint32_t &t)
{
    feed(e, kLow, 10, t);
}

} // namespace

// ---- entering sends Enter, leaving sends Leave -----------------------------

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
    // The whole difference from the Trigger, which emits nothing on leaving.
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

// ---- two consecutive samples, on BOTH edges --------------------------------

static void one_sample_on_either_side_is_not_an_edge()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    // In for one sample, out for one, repeatedly: neither run ever reaches two.
    Counts c;
    for (int i = 0; i < 10; i++)
    {
        c += feed(e, kHigh, 1, t);
        c += feed(e, kLow, 1, t);
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                     "a single sample on one side was read as a crossing");
}

// ---- the minimum interval, per edge ---------------------------------------

static void a_second_enter_inside_the_minimum_interval_is_discarded_not_deferred()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    feed(e, kHigh, 2, t);                     // Enter
    feed(e, kLow, 2, t);                      // Leave, 100 ms later
    const Counts back = feed(e, kHigh, 2, t); // qualifies 200 ms after the Enter
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, back.enters,
                                     "a second Enter inside the press interval was emitted");

    // Deferral would deliver it once the interval expired; discarding does not,
    // and the switch is still inside its range the whole time.
    const Counts held = feed(e, kHigh, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, held.enters,
                                     "a discarded Enter was delivered when the interval expired");
}

static void an_on_then_off_inside_the_interval_sends_the_start_and_loses_the_stop()
{
    // Stated of THIS control: the 400 ms window is one per control, so a flick
    // completed inside it sends the start and loses the stop. That leaves the
    // camera recording with the switch already out -- the same
    // control-versus-camera disagreement a baseline accepts, shown on the OSD
    // and corrected by moving the control, not a defect to be engineered
    // around.
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts in = feed(e, kHigh, 2, t);
    TEST_ASSERT_EQUAL_UINT32(1, in.enters);

    const uint32_t sinceEnter = 100; // two samples at 50 ms
    TEST_ASSERT_TRUE(sinceEnter < ControlEvaluator::Config().minIntervalMs);

    const Counts out = feed(e, kLow, 2, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, out.leaves,
                                     "the Leave of a sub-400 ms flick was sent; 7.31 says it is lost");

    // And it is LOST, not deferred: nothing arrives once the window expires.
    const Counts after = feed(e, kLow, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, after.total(),
                                     "the discarded Leave was re-emitted after the interval");
}

static void the_opposite_edge_is_sent_once_the_window_has_passed()
{
    // The window is a window, not a suppression of the Leave: hold past 400 ms
    // and the next crossing is commanded normally.
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts in = feed(e, kHigh, 10, t); // 500 ms inside the range
    TEST_ASSERT_EQUAL_UINT32(1, in.enters);

    const Counts out = feed(e, kLow, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, out.leaves,
                                     "a Leave outside the interval was suppressed");
}

// ---- the baseline, and what it consumes ------------------------------------

static void a_switch_found_inside_its_range_is_adopted_with_no_command()
{
    // A control sitting inside its range when a baseline is taken is
    // adopted without a command; the OSD shows the camera's truth and the pilot
    // moves the control.
    SwitchEvaluator e(config());
    uint32_t t = 0;

    const Counts in = feed(e, kHigh, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, in.total(), "the first baseline emitted an edge");
    TEST_ASSERT_TRUE_MESSAGE(e.active(), "the latch was not established from the nominal range");
}

static void the_first_crossing_out_of_an_adopted_range_is_a_real_leave()
{
    // The other half of adoption: the Leave button is baselined armed, so the
    // pilot's first move out of the range is the crossing that reconciles.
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

    // The epoch was not adopted from it either, so the first VALID sample is
    // still the baseline and still emits nothing.
    const Counts c = feed(e, kLow, 10, t, 1, true);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                     "the first qualified sample after an invalid one emitted an edge");
}

static void every_re_baseline_path_behaves_identically()
{
    // The re-baseline is ONE rule: a new epoch, configure() and rebaseline()
    // all route the next qualified sample through the same function.
    const uint16_t inside = kHigh;

    { // a new epoch, with the switch inside the range
        SwitchEvaluator e(config());
        uint32_t t = 0;
        settleOutside(e, t);
        feed(e, inside, 10, t); // Enter, then settled inside
        const Counts c = feed(e, inside, 10, t, 2);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "an epoch change emitted an edge");
    }
    { // configure(): Save Changes, Load Config
        SwitchEvaluator e(config());
        uint32_t t = 0;
        settleOutside(e, t);
        feed(e, inside, 10, t);
        e.configure(config());
        const Counts c = feed(e, inside, 10, t);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "configure() emitted an edge");
    }
    { // rebaseline(): a Switch Camera press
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

    feed(e, kHigh, 1, t);                      // one ACTIVE sample, run of one
    const Counts c = feed(e, kHigh, 10, t, 2); // the run is broken by the epoch
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                     "a half-qualified edge survived a re-baseline");
}

static void a_range_change_re_baselines_from_the_new_nominal_range()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);
    TEST_ASSERT_FALSE(e.active());

    // The user moves the range onto where the switch already sits.
    ControlEvaluator::Config c = config();
    c.range = {900, 1100};
    e.configure(c);

    const Counts after = feed(e, kLow, 10, t);
    TEST_ASSERT_TRUE_MESSAGE(e.active(), "the latch was not re-established from the new range");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, after.total(),
                                     "moving the range onto the switch emitted an edge");
}

// ---- the hysteresis band, at both ends -------------------------------------

static void the_band_is_crossed_on_the_way_in_and_on_the_way_out()
{
    // Range 1700..2100 with 10 us: enter at 1710, leave below 1690.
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

// ---- validity, on both edges: a frozen press is lost, never queued ---------

static void a_freeze_acts_on_no_transition_and_loses_the_edge()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts frozen = feed(e, kHigh, 10, t, 1, false);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, frozen.total(),
                                     "an AUX transition was acted on while RC data was invalid");

    // Recovery arrives as a new epoch with the switch still up: a baseline.
    const Counts recovered = feed(e, kHigh, 10, t, 2);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, recovered.total(),
                                     "an edge made during a freeze was delivered on recovery");
    TEST_ASSERT_TRUE(e.active());
}

static void an_invalid_sample_breaks_the_two_sample_run_on_either_edge()
{
    // Both of the two consecutive samples must have passed their own bracket.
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

// ---- a frame too short for the channel -------------------------------------

static void a_frame_that_does_not_carry_the_channel_moves_nothing()
{
    SwitchEvaluator e(config(8)); // channel 12, on an 8-channel receiver
    uint32_t t = 0;

    // Eight channels carried, AUX8 asked for: ControlSample::aux() cannot read it.
    const Counts c = feed(e, kHigh, 20, t, 1, true, 8);

    TEST_ASSERT_EQUAL_UINT32(0, c.total());
    TEST_ASSERT_FALSE_MESSAGE(e.active(),
                              "a channel the frame does not carry was read as active");
}

// ---- the fixed axis: 900-2100 us, a value beyond it read at the limit ------

// The case the clamp exists for. A two-position switch held full high reports
// above the axis, and config() above ends its range exactly on the ceiling --
// which is what a pilot draws. Without the clamp that pair produces no Enter
// at all, so the most ordinary Record switch on the bench is the one that
// could not work.
static void a_switch_held_full_high_enters_a_range_that_ends_on_the_ceiling()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;
    settleOutside(e, t);

    const Counts in = feed(e, 2115, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, in.enters, "a full-high switch never entered its range");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, in.leaves, "holding full high sent a Leave");
    TEST_ASSERT_TRUE(e.active());

    // And back down: the lower edge is not on a limit, so it is unchanged.
    const Counts out = feed(e, kLow, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, out.leaves, "a full-high switch never left its range");
    TEST_ASSERT_FALSE(e.active());
}

// Two values that differ only above the ceiling are one position as far as the
// control is concerned, so drift up there is not a stream of edges.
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

// A switch already held full high when the bridge starts is adopted INSIDE its
// range with no command: the baseline evaluates at the limit
// exactly as update() does, so start-up does not fire a phantom Enter.
static void a_switch_already_full_high_is_adopted_with_no_command()
{
    SwitchEvaluator e(config());
    uint32_t t = 0;

    const Counts c = feed(e, 2115, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "adoption above the axis commanded something");
    TEST_ASSERT_TRUE_MESSAGE(e.active(), "a switch resting above the axis adopted as outside");

    // The first crossing away from it is real.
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
