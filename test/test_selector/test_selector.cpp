#include <unity.h>

#include "SelectorEvaluator.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint16_t kBoundary = 1500;
const uint16_t kLow = 1000;
const uint16_t kHigh = 1900;

const uint16_t kVP = cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo);
const uint16_t kVPB = kVP | cameraModeBit(CameraMode::Burst);

ControlEvaluator::Config config(bool cycleLow = true, uint16_t boundaryUs = kBoundary,
                                uint8_t aux = 1, uint16_t modes = kVP,
                                uint16_t boundary2Us = kSelectorDefaultBoundary2Us)
{
    ControlEvaluator::Config c;
    c.aux = aux;
    c.boundaryUs = boundaryUs;
    c.boundary2Us = boundary2Us;
    c.layout = selectorLayout(modes, cycleLow);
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
    uint32_t video = 0;
    uint32_t photo = 0;
    uint32_t burst = 0;
    uint32_t other = 0;
    uint32_t nonRegion = 0;

    uint32_t total() const { return video + photo + burst + other + nonRegion; }

    Counts &operator+=(const Counts &o)
    {
        video += o.video;
        photo += o.photo;
        burst += o.burst;
        other += o.other;
        nonRegion += o.nonRegion;
        return *this;
    }
};

Counts feed(SelectorEvaluator &e, uint16_t v, int n, uint32_t &t, uint32_t epoch = 1,
            bool valid = true, uint8_t count = 8)
{
    Counts c;
    for (int i = 0; i < n; i++)
    {
        const ControlEvent ev = e.update(sampleOf(v, epoch, valid, 1500, count), t);
        if (ev.kind == ControlEventKind::Region)
        {
            if (ev.region == CameraMode::Video)
                c.video++;
            else if (ev.region == CameraMode::Photo)
                c.photo++;
            else if (ev.region == CameraMode::Burst)
                c.burst++;
            else
                c.other++;
        }
        else if (ev.kind != ControlEventKind::None)
        {
            c.nonRegion++;
        }
        t += 50;
    }
    return c;
}

void settleLow(SelectorEvaluator &e, uint32_t &t)
{
    feed(e, kLow, 10, t);
}

} // namespace

static void crossing_up_commands_the_high_regions_mode_and_staying_commands_nothing()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    const Counts c = feed(e, kHigh, 20, t);

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c.photo,
                                     "crossing into the high region did not command Photo exactly once");
    TEST_ASSERT_EQUAL_UINT32(1, c.total());
}

static void crossing_down_commands_the_low_regions_mode_and_staying_commands_nothing()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);
    feed(e, kHigh, 10, t);

    const Counts c = feed(e, kLow, 20, t);

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c.video,
                                     "crossing into the low region did not command Video exactly once");
    TEST_ASSERT_EQUAL_UINT32(1, c.total());
}

static void each_sweep_is_another_pair()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    Counts c;
    for (int i = 0; i < 3; i++)
    {
        c += feed(e, kHigh, 10, t);
        c += feed(e, kLow, 10, t);
    }
    TEST_ASSERT_EQUAL_UINT32(3, c.photo);
    TEST_ASSERT_EQUAL_UINT32(3, c.video);
}

static void orientation_swaps_which_mode_each_region_commands()
{
    SelectorEvaluator e(config(false));
    uint32_t t = 0;
    settleLow(e, t);

    const Counts up = feed(e, kHigh, 10, t);
    const Counts down = feed(e, kLow, 10, t);

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, up.video,
                                     "with cycleLow false the high region did not command Video");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, down.photo,
                                     "with cycleLow false the low region did not command Photo");
    TEST_ASSERT_EQUAL_UINT32(0, up.photo + down.video);
}

static void a_region_event_never_names_other()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    Counts c;
    for (int i = 0; i < 4; i++)
    {
        c += feed(e, kHigh, 10, t);
        c += feed(e, kLow, 10, t);
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.other,
                                     "a Selector named a mode that is never a control's target");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.nonRegion,
                                     "a Selector emitted an event that was not a Region");
}

static void one_sample_past_the_boundary_is_not_a_crossing()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    Counts c;
    for (int i = 0; i < 10; i++)
    {
        c += feed(e, kHigh, 1, t);
        c += feed(e, kLow, 1, t);
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                     "a single sample past the boundary was read as a crossing");
}

static void a_one_sample_excursion_sends_nothing_on_the_return()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);
    feed(e, kHigh, 10, t);

    Counts c = feed(e, kLow, 1, t);
    c += feed(e, kHigh, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "a one-sample excursion re-sent the region's mode");
}

static void a_second_crossing_of_the_same_sense_inside_the_interval_is_discarded()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    TEST_ASSERT_EQUAL_UINT32(1, feed(e, kHigh, 2, t).photo);
    feed(e, kLow, 2, t);
    const Counts back = feed(e, kHigh, 2, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, back.photo,
                                     "a second upward crossing inside the minimum interval was commanded");

    const Counts after = feed(e, kHigh, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, after.total(),
                                     "a discarded crossing was re-emitted once the interval expired");
}

static void a_sweep_inside_the_interval_commands_the_first_region_only()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    const Counts up = feed(e, kHigh, 2, t);
    const Counts down = feed(e, kLow, 2, t);

    TEST_ASSERT_EQUAL_UINT32(1, up.photo);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, down.video,
                                     "the return crossing of a sub-400 ms sweep was commanded");

    const Counts after = feed(e, kLow, 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, after.total(),
                                     "the discarded crossing was re-emitted after the interval");
}

static void a_sweep_outside_the_interval_commands_both_regions()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    const Counts up = feed(e, kHigh, 10, t);
    const Counts down = feed(e, kLow, 10, t);

    TEST_ASSERT_EQUAL_UINT32(1, up.photo);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, down.video,
                                     "a crossing outside the interval was suppressed");
}

static void a_value_inside_the_hysteresis_band_does_not_cross()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    const uint16_t h = ControlEvaluator::Config().hysteresisUs;
    const Counts c = feed(e, (uint16_t)(kBoundary + h - 1), 20, t);

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                     "a value inside the hysteresis band crossed the boundary");
}

static void the_boundary_is_crossed_at_plus_hysteresis_and_left_at_minus()
{
    const uint16_t h = ControlEvaluator::Config().hysteresisUs;

    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    const Counts up = feed(e, (uint16_t)(kBoundary + h), 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, up.photo,
                                     "boundary + hysteresis did not enter the high region");

    const Counts held = feed(e, (uint16_t)(kBoundary - h + 1), 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, held.total(),
                                     "the high region was left before boundary - hysteresis");

    const Counts down = feed(e, (uint16_t)(kBoundary - h - 1), 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, down.video,
                                     "below boundary - hysteresis did not enter the low region");
}

static void a_selector_found_in_a_region_is_adopted_with_no_command()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;

    const Counts c = feed(e, kHigh, 20, t);

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                     "a region occupied at baseline was commanded");
    TEST_ASSERT_TRUE(e.active());
}

static void the_first_crossing_out_of_an_adopted_region_is_real()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    feed(e, kHigh, 20, t);

    const Counts c = feed(e, kLow, 10, t);

    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c.video,
                                     "the first crossing out of an adopted region was swallowed");
}

static void an_unqualified_first_sample_establishes_nothing()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;

    const Counts bad = feed(e, kHigh, 5, t, 1, false);
    TEST_ASSERT_EQUAL_UINT32(0, bad.total());

    const Counts good = feed(e, kLow, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, good.total(),
                                     "an unqualified sample was used as the baseline");
}

static void every_re_baseline_path_behaves_identically()
{
    {
        SelectorEvaluator e(config());
        uint32_t t = 0;
        settleLow(e, t);

        const Counts c = feed(e, kHigh, 20, t, 2);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "a new epoch commanded a mode");
    }
    {
        SelectorEvaluator e(config());
        uint32_t t = 0;
        settleLow(e, t);

        e.configure(config());
        const Counts c = feed(e, kHigh, 20, t);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "configure() commanded a mode");
    }
    {
        SelectorEvaluator e(config());
        uint32_t t = 0;
        settleLow(e, t);

        e.rebaseline();
        const Counts c = feed(e, kHigh, 20, t);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "rebaseline() commanded a mode");
    }
}

static void a_boundary_change_re_baselines_from_the_new_nominal_boundary()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);
    feed(e, kHigh, 10, t);

    e.configure(config(true, 2000));
    const Counts adopt = feed(e, kHigh, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, adopt.total(),
                                     "re-baselining onto a new boundary commanded a mode");
    TEST_ASSERT_FALSE_MESSAGE(e.active(),
                              "1900 was still read as the high region under a 2000 boundary");

    const Counts up = feed(e, 2100, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, up.photo,
                                     "the first crossing of the new boundary was not commanded");
}

static void a_freeze_acts_on_no_transition_and_loses_the_crossing()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    const Counts frozen = feed(e, kHigh, 10, t, 1, false);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, frozen.total(),
                                     "a crossing was commanded while the sample was invalid");

    const Counts recovered = feed(e, kHigh, 10, t, 2);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, recovered.total(),
                                     "a crossing lost to the freeze was delivered on recovery");
    TEST_ASSERT_TRUE(e.active());
}

static void samples_that_fail_the_bracket_without_an_epoch_change_are_not_a_recovery()
{
    SelectorEvaluator e(config());
    uint32_t t = 0;
    settleLow(e, t);

    const Counts frozen = feed(e, kHigh, 10, t, 1, false);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, frozen.total(),
                                     "a crossing was commanded from samples that failed the bracket");

    const Counts resumed = feed(e, kHigh, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, resumed.photo,
                                     "a crossing observed after the bracket recovered was swallowed");
}

static void an_invalid_sample_breaks_the_two_sample_run_on_either_crossing()
{
    for (int pass = 0; pass < 2; pass++)
    {
        const uint16_t from = pass == 0 ? kLow : kHigh;
        const uint16_t to = pass == 0 ? kHigh : kLow;

        SelectorEvaluator e(config());
        uint32_t t = 0;
        settleLow(e, t);
        if (pass == 1)
        {
            feed(e, kHigh, 10, t);
        }
        (void)from;

        Counts c;
        c += feed(e, to, 1, t);
        c += feed(e, to, 1, t, 1, false);
        c += feed(e, to, 1, t);

        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(),
                                         "an invalid sample counted as one of the two consecutive samples");
    }
}

static void a_frame_that_does_not_carry_the_channel_moves_nothing()
{
    SelectorEvaluator e(config(true, kBoundary, 8));
    uint32_t t = 0;

    const Counts c = feed(e, kHigh, 20, t, 1, true, 8);

    TEST_ASSERT_EQUAL_UINT32(0, c.total());
    TEST_ASSERT_FALSE_MESSAGE(e.active(),
                              "a channel the frame does not carry was read as the high region");
}

static void a_sweep_past_both_limits_commands_both_regions_at_every_usable_boundary()
{
    const uint16_t usable[3] = {kBoundary, 911, 2090};
    for (uint8_t i = 0; i < 3; i++)
    {
        SelectorEvaluator e(config(true, usable[i]));
        uint32_t t = 0;

        Counts c;
        c += feed(e, 700, 10, t);
        c += feed(e, 2400, 10, t);
        c += feed(e, 700, 10, t);

        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c.photo, "the high region was never commanded");
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c.video, "the low region was never commanded");
        TEST_ASSERT_EQUAL_UINT32(0, c.other);
        TEST_ASSERT_EQUAL_UINT32(0, c.nonRegion);
    }
}

static void a_boundary_one_step_outside_the_usable_span_loses_a_region()
{
    {
        SelectorEvaluator e(config(true, 910));
        uint32_t t = 0;
        Counts c;
        c += feed(e, 2400, 10, t);
        c += feed(e, 700, 10, t);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.video,
                                         "a boundary at 910 delivered a low region the validator refuses it for");
    }
    {
        SelectorEvaluator e(config(true, 2091));
        uint32_t t = 0;
        Counts c;
        c += feed(e, 700, 10, t);
        c += feed(e, 2400, 10, t);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.photo,
                                         "a boundary at 2091 delivered a high region the validator refuses it for");
    }
}

namespace
{
const uint16_t kPos[3] = {1000, 1500, 2000};
const uint16_t kLower = 1250;
const uint16_t kUpper = 1750;
} // namespace

static void three_modes_are_three_regions_each_commanding_its_mode_on_entry()
{
    SelectorEvaluator e(config(true, kLower, 1, kVPB, kUpper));
    uint32_t t = 0;
    feed(e, kPos[0], 10, t);

    const Counts mid = feed(e, kPos[1], 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, mid.photo, "the middle position did not command Photo once");
    TEST_ASSERT_EQUAL_UINT32(1, mid.total());

    const Counts top = feed(e, kPos[2], 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, top.burst, "the top position did not command Burst once");
    TEST_ASSERT_EQUAL_UINT32(1, top.total());

    const Counts back = feed(e, kPos[1], 20, t);
    TEST_ASSERT_EQUAL_UINT32(1, back.photo);
    TEST_ASSERT_EQUAL_UINT32(1, back.total());

    const Counts low = feed(e, kPos[0], 20, t);
    TEST_ASSERT_EQUAL_UINT32(1, low.video);
    TEST_ASSERT_EQUAL_UINT32(1, low.total());
}

static void a_flick_across_both_boundaries_commands_only_the_region_it_lands_in()
{
    SelectorEvaluator e(config(true, kLower, 1, kVPB, kUpper));
    uint32_t t = 0;
    feed(e, kPos[0], 10, t);

    const Counts up = feed(e, kPos[2], 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, up.burst, "a flick to the top did not command Burst");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, up.photo, "a flick to the top commanded the middle region");
    TEST_ASSERT_EQUAL_UINT32(1, up.total());

    const Counts down = feed(e, kPos[0], 20, t);
    TEST_ASSERT_EQUAL_UINT32(1, down.video);
    TEST_ASSERT_EQUAL_UINT32(1, down.total());
}

static void a_passage_through_the_middle_for_one_sample_commands_nothing_there()
{
    SelectorEvaluator e(config(true, kLower, 1, kVPB, kUpper));
    uint32_t t = 0;
    feed(e, kPos[0], 10, t);

    Counts c = feed(e, kPos[1], 1, t);
    c += feed(e, kPos[2], 20, t);
    TEST_ASSERT_EQUAL_UINT32(0, c.photo);
    TEST_ASSERT_EQUAL_UINT32(1, c.burst);
}

static void a_one_sample_excursion_from_the_middle_sends_nothing_on_the_return()
{
    SelectorEvaluator e(config(true, kLower, 1, kVPB, kUpper));
    uint32_t t = 0;
    feed(e, kPos[1], 10, t);

    Counts c = feed(e, kPos[2], 1, t);
    c += feed(e, kPos[1], 20, t);
    c += feed(e, kPos[0], 1, t);
    c += feed(e, kPos[1], 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "a one-sample excursion re-sent the middle mode");
}

static void the_reverse_order_puts_video_at_the_top()
{
    SelectorEvaluator e(config(false, kLower, 1, kVPB, kUpper));
    uint32_t t = 0;
    feed(e, kPos[1], 10, t);

    const Counts top = feed(e, kPos[2], 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, top.video, "reversed, the top did not command Video");
    const Counts low = feed(e, kPos[0], 20, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, low.burst, "reversed, the bottom did not command Burst");
    TEST_ASSERT_EQUAL_UINT32(2, top.total() + low.total());
}

static void each_boundary_carries_its_own_hysteresis()
{
    SelectorEvaluator e(config(true, kLower, 1, kVPB, kUpper));
    uint32_t t = 0;
    feed(e, kPos[1], 10, t);

    Counts c = feed(e, kUpper + RangeEvaluator::kDefaultHysteresisUs - 1, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "the upper boundary was crossed inside its band");
    c = feed(e, kUpper + RangeEvaluator::kDefaultHysteresisUs, 10, t);
    TEST_ASSERT_EQUAL_UINT32(1, c.burst);
    c = feed(e, kUpper - RangeEvaluator::kDefaultHysteresisUs, 10, t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.total(), "the upper boundary was left inside its band");
    c = feed(e, kUpper - RangeEvaluator::kDefaultHysteresisUs - 1, 10, t);
    TEST_ASSERT_EQUAL_UINT32(1, c.photo);
}

static void two_of_three_modes_are_two_regions_whichever_two()
{
    const uint16_t VB = cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Burst);
    SelectorEvaluator e(config(true, kBoundary, 1, VB));
    uint32_t t = 0;
    settleLow(e, t);

    const Counts up = feed(e, kHigh, 10, t);
    const Counts down = feed(e, kLow, 10, t);
    TEST_ASSERT_EQUAL_UINT32(1, up.burst);
    TEST_ASSERT_EQUAL_UINT32(1, down.video);
    TEST_ASSERT_EQUAL_UINT32(2, up.total() + down.total());

    const ControlReading r = e.reading();
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, r.edges, "two regions reported a second boundary");
}

static void the_reading_reports_both_boundaries_and_the_region_held()
{
    SelectorEvaluator e(config(true, kLower, 1, kVPB, kUpper));
    uint32_t t = 0;
    feed(e, kPos[2], 10, t);

    const ControlReading r = e.reading();
    TEST_ASSERT_EQUAL_UINT8(2, r.edges);
    TEST_ASSERT_EQUAL_UINT8(2, r.region);
    TEST_ASSERT_EQUAL_UINT32(kLower + RangeEvaluator::kDefaultHysteresisUs, r.thresholds.enterFrom);
    TEST_ASSERT_EQUAL_UINT32(kUpper + RangeEvaluator::kDefaultHysteresisUs, r.thresholds2.enterFrom);
    TEST_ASSERT_EQUAL_UINT32(kUpper - RangeEvaluator::kDefaultHysteresisUs, r.thresholds2.leaveUnder);

    feed(e, kPos[1], 10, t);
    TEST_ASSERT_EQUAL_UINT8(1, e.reading().region);
}

static void the_layout_follows_the_enabled_set_and_the_orientation()
{
    const uint16_t V = cameraModeBit(CameraMode::Video), P = cameraModeBit(CameraMode::Photo),
                   B = cameraModeBit(CameraMode::Burst);

    SelectorLayout l = selectorLayout(V | P | B, true);
    TEST_ASSERT_EQUAL_UINT8(3, l.regions);
    TEST_ASSERT_EQUAL(CameraMode::Video, l.modes[0]);
    TEST_ASSERT_EQUAL(CameraMode::Photo, l.modes[1]);
    TEST_ASSERT_EQUAL(CameraMode::Burst, l.modes[2]);

    l = selectorLayout(V | P | B, false);
    TEST_ASSERT_EQUAL(CameraMode::Burst, l.modes[0]);
    TEST_ASSERT_EQUAL(CameraMode::Photo, l.modes[1]);
    TEST_ASSERT_EQUAL(CameraMode::Video, l.modes[2]);

    l = selectorLayout(P | B, true);
    TEST_ASSERT_EQUAL_UINT8(2, l.regions);
    TEST_ASSERT_EQUAL(CameraMode::Photo, l.modes[0]);
    TEST_ASSERT_EQUAL(CameraMode::Burst, l.modes[1]);

    l = selectorLayout(B, false);
    TEST_ASSERT_EQUAL_UINT8(2, l.regions);
    TEST_ASSERT_EQUAL(CameraMode::Burst, l.modes[0]);
    TEST_ASSERT_EQUAL(CameraMode::Burst, l.modes[1]);

    l = selectorLayout(cameraModeBit(CameraMode::Other), true);
    TEST_ASSERT_EQUAL_UINT8(2, l.regions);
    TEST_ASSERT_EQUAL(CameraMode::Video, l.modes[0]);
    TEST_ASSERT_EQUAL(CameraMode::Video, l.modes[1]);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(crossing_up_commands_the_high_regions_mode_and_staying_commands_nothing);
    RUN_TEST(crossing_down_commands_the_low_regions_mode_and_staying_commands_nothing);
    RUN_TEST(each_sweep_is_another_pair);
    RUN_TEST(orientation_swaps_which_mode_each_region_commands);
    RUN_TEST(a_region_event_never_names_other);
    RUN_TEST(one_sample_past_the_boundary_is_not_a_crossing);
    RUN_TEST(a_one_sample_excursion_sends_nothing_on_the_return);
    RUN_TEST(a_second_crossing_of_the_same_sense_inside_the_interval_is_discarded);
    RUN_TEST(a_sweep_inside_the_interval_commands_the_first_region_only);
    RUN_TEST(a_sweep_outside_the_interval_commands_both_regions);
    RUN_TEST(a_value_inside_the_hysteresis_band_does_not_cross);
    RUN_TEST(the_boundary_is_crossed_at_plus_hysteresis_and_left_at_minus);
    RUN_TEST(a_selector_found_in_a_region_is_adopted_with_no_command);
    RUN_TEST(the_first_crossing_out_of_an_adopted_region_is_real);
    RUN_TEST(an_unqualified_first_sample_establishes_nothing);
    RUN_TEST(every_re_baseline_path_behaves_identically);
    RUN_TEST(a_boundary_change_re_baselines_from_the_new_nominal_boundary);
    RUN_TEST(a_freeze_acts_on_no_transition_and_loses_the_crossing);
    RUN_TEST(samples_that_fail_the_bracket_without_an_epoch_change_are_not_a_recovery);
    RUN_TEST(an_invalid_sample_breaks_the_two_sample_run_on_either_crossing);
    RUN_TEST(a_frame_that_does_not_carry_the_channel_moves_nothing);
    RUN_TEST(a_sweep_past_both_limits_commands_both_regions_at_every_usable_boundary);
    RUN_TEST(a_boundary_one_step_outside_the_usable_span_loses_a_region);
    RUN_TEST(three_modes_are_three_regions_each_commanding_its_mode_on_entry);
    RUN_TEST(a_flick_across_both_boundaries_commands_only_the_region_it_lands_in);
    RUN_TEST(a_passage_through_the_middle_for_one_sample_commands_nothing_there);
    RUN_TEST(a_one_sample_excursion_from_the_middle_sends_nothing_on_the_return);
    RUN_TEST(the_reverse_order_puts_video_at_the_top);
    RUN_TEST(each_boundary_carries_its_own_hysteresis);
    RUN_TEST(two_of_three_modes_are_two_regions_whichever_two);
    RUN_TEST(the_reading_reports_both_boundaries_and_the_region_held);
    RUN_TEST(the_layout_follows_the_enabled_set_and_the_orientation);
    return UNITY_END();
}
