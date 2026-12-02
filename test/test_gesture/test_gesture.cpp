// StickGesture: the Setup-entry stick gesture's recogniser (three pitch-low
// excursions, no position a native FC stick command, fixed 1250/1750 us
// thresholds, recognition only on current RC data after pitch is seen
// centred), walked with scripted sample streams at the 10 Hz control poll,
// and at 20 Hz to show the bounds are in time.

#include <unity.h>

#include "StickGesture.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint16_t kMid = 1500;
const uint16_t kBack = 1000; // pitch pulled, and throttle down
const uint16_t kDeflect = 1800;

struct Stream
{
    StickGesture g;
    uint32_t t;
    uint32_t period;
    uint32_t epoch;
    int recognised;
    uint32_t recognisedAt;

    explicit Stream(uint32_t periodMs, uint32_t start = 1000)
        : t(start), period(periodMs), epoch(1), recognised(0), recognisedAt(0)
    {
    }
};

// MSP_RC's order: roll, pitch, yaw, throttle, and one AUX.
ControlSample sticks(uint16_t roll, uint16_t pitch, uint16_t yaw, uint16_t throttle, uint32_t epoch)
{
    ControlSample s;
    s.values[0] = roll;
    s.values[1] = pitch;
    s.values[2] = yaw;
    s.values[3] = throttle;
    s.values[4] = 1000;
    s.count = 5;
    s.valid = true;
    s.epoch = epoch;
    return s;
}

void feed(Stream &st, const ControlSample &s)
{
    st.g.sample(s, st.t);
    if (st.g.takeRecognised())
    {
        st.recognised++;
        st.recognisedAt = st.t;
    }
    st.t += st.period;
}

// Samples for `ms` from st.t, one period apart, every axis at rest but pitch.
void hold(Stream &st, uint16_t pitch, uint32_t ms)
{
    for (uint32_t e = 0; e < ms; e += st.period)
    {
        feed(st, sticks(kMid, pitch, kMid, kBack, st.epoch));
    }
}

void pump(Stream &st, uint32_t lowMs = 400, uint32_t centredMs = 400)
{
    hold(st, kBack, lowMs);
    hold(st, kMid, centredMs);
}

} // namespace

// ---- the gesture -----------------------------------------------------------

static void three_pumps_are_recognised_at_20_hz()
{
    Stream st(50);
    hold(st, kMid, 500);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());

    pump(st);
    TEST_ASSERT_EQUAL_UINT8(1, st.g.progress());
    pump(st);
    TEST_ASSERT_EQUAL_UINT8(2, st.g.progress());

    hold(st, kBack, 400);
    TEST_ASSERT_EQUAL_UINT8(2, st.g.progress());
    const uint32_t returned = st.t;
    hold(st, kMid, 250);
    TEST_ASSERT_EQUAL_UINT8(3, st.g.progress());
    TEST_ASSERT_EQUAL_INT(0, st.recognised);

    hold(st, kMid, 1000);
    TEST_ASSERT_EQUAL_INT(1, st.recognised);
    TEST_ASSERT_EQUAL_UINT32(returned + StickGesture::kDwellMinMs, st.recognisedAt);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());
    TEST_ASSERT_FALSE(st.g.inProgress());
}

static void three_pumps_are_recognised_at_10_hz()
{
    // The dwell floor is three samples here.
    Stream st(100);
    hold(st, kMid, 300);
    pump(st, 300, 300);
    pump(st, 300, 300);
    pump(st, 300, 300);
    hold(st, kMid, 100);
    TEST_ASSERT_EQUAL_INT(1, st.recognised);
}

static void a_stick_left_back_after_the_third_pull_opens_nothing()
{
    // A pump is the pull and the return.
    Stream st(50);
    hold(st, kMid, 500);
    pump(st);
    pump(st);
    hold(st, kBack, 1000);
    TEST_ASSERT_EQUAL_INT(0, st.recognised);
    TEST_ASSERT_FALSE(st.g.inProgress());
}

static void the_third_centred_dwell_must_qualify()
{
    Stream st(50);
    hold(st, kMid, 500);
    pump(st);
    pump(st);
    pump(st, 400, 250);
    hold(st, kBack, 400);
    hold(st, kMid, 1000);
    TEST_ASSERT_EQUAL_INT(0, st.recognised);
}

static void the_dwell_bounds_are_inclusive()
{
    Stream st(50);
    hold(st, kMid, 500);
    pump(st, 300, 900);
    pump(st, 900, 300);
    pump(st, 300, 300);
    hold(st, kMid, 50);
    TEST_ASSERT_EQUAL_INT(1, st.recognised);
}

static void a_flick_under_the_floor_starts_it_again()
{
    Stream st(50);
    hold(st, kMid, 500);
    pump(st);
    TEST_ASSERT_EQUAL_UINT8(1, st.g.progress());
    pump(st, 250, 400);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());

    // The return was centred, so the next pull is a first pump.
    pump(st);
    TEST_ASSERT_EQUAL_UINT8(1, st.g.progress());
}

static void a_hold_past_the_ceiling_starts_it_again()
{
    Stream st(50);
    hold(st, kMid, 500);
    pump(st, 950, 400);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());

    Stream c(50);
    hold(c, kMid, 500);
    pump(c, 400, 950);
    TEST_ASSERT_EQUAL_UINT8(1, c.g.progress());
    hold(c, kBack, 400);
    TEST_ASSERT_EQUAL_UINT8(0, c.g.progress());
    TEST_ASSERT_FALSE(c.g.inProgress());
}

static void a_short_centred_dwell_starts_it_again()
{
    Stream st(50);
    hold(st, kMid, 500);
    pump(st, 400, 250);
    TEST_ASSERT_EQUAL_UINT8(1, st.g.progress());
    hold(st, kBack, 400);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());

    // Pitch was low when it reset, so nothing counts until it is centred.
    pump(st);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());
    pump(st);
    TEST_ASSERT_EQUAL_UINT8(1, st.g.progress());
}

static void the_ceiling_runs_without_a_sample()
{
    Stream st(50);
    hold(st, kMid, 500);
    hold(st, kBack, 400);
    const uint32_t pulled = st.t - 400;
    TEST_ASSERT_TRUE(st.g.inProgress());
    st.g.tick(pulled + StickGesture::kDwellMaxMs);
    TEST_ASSERT_TRUE(st.g.inProgress());
    st.g.tick(pulled + StickGesture::kDwellMaxMs + 1);
    TEST_ASSERT_FALSE(st.g.inProgress());
}

static void the_slowest_gesture_the_dwells_allow_is_inside_the_total()
{
    Stream st(50);
    hold(st, kMid, 500);
    const uint32_t first = st.t;
    pump(st, 900, 900);
    pump(st, 900, 900);
    pump(st, 900, 900);
    TEST_ASSERT_EQUAL_INT(1, st.recognised);
    TEST_ASSERT_TRUE(st.recognisedAt - first <= StickGesture::kTotalMs);
}

// ---- rest, and the fixed thresholds ----------------------------------------

static void roll_yaw_or_throttle_leaving_rest_starts_it_again()
{
    const ControlSample breaks[] = {
        sticks(kDeflect, kMid, kMid, kBack, 1),
        sticks(kMid, kMid, 1200, kBack, 1),
        sticks(kMid, kMid, kMid, 1300, 1),
    };
    for (const ControlSample &b : breaks)
    {
        Stream st(50);
        hold(st, kMid, 500);
        pump(st);
        pump(st);
        feed(st, b);
        TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());
        TEST_ASSERT_FALSE(st.g.inProgress());

        // From nothing: pitch has to be seen centred at rest again.
        hold(st, kMid, 400);
        pump(st);
        TEST_ASSERT_EQUAL_UINT8(1, st.g.progress());
    }
}

static void pitch_pushed_up_is_no_part_of_it()
{
    Stream st(50);
    hold(st, kMid, 500);
    pump(st);
    hold(st, kDeflect, 50);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());
    TEST_ASSERT_FALSE(st.g.inProgress());
}

static void a_control_check_abandons_on_the_first_roll_sample()
{
    // A pre-flight check moves every axis.
    Stream st(50);
    hold(st, kMid, 500);
    hold(st, kBack, 400);
    feed(st, sticks(kDeflect, kMid, kMid, kBack, 1));
    TEST_ASSERT_FALSE(st.g.inProgress());
    hold(st, kMid, 400);
    pump(st);
    pump(st);
    TEST_ASSERT_EQUAL_UINT8(2, st.g.progress());
}

static void the_thresholds_are_fixed()
{
    // Low is below 1250, high above 1750, between is centred.
    Stream st(50);
    for (uint32_t e = 0; e < 500; e += 50)
    {
        feed(st, sticks(1750, 1250, 1251, 1249, 1));
    }
    for (uint32_t e = 0; e < 400; e += 50)
    {
        feed(st, sticks(1250, 1249, 1750, 1249, 1));
    }
    feed(st, sticks(1750, 1250, 1250, 1249, 1));
    TEST_ASSERT_EQUAL_UINT8(1, st.g.progress());

    feed(st, sticks(1750, 1250, 1250, 1250, 1));
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());
}

// ---- baseline, current RC data, the epoch ----------------------------------

static void a_stick_held_back_since_power_up_starts_nothing()
{
    Stream st(50);
    hold(st, kBack, 600);
    hold(st, kMid, 400);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());
    pump(st);
    pump(st);
    pump(st);
    TEST_ASSERT_EQUAL_INT(1, st.recognised);
}

static void the_fcs_mid_stick_initialisation_is_not_rest()
{
    // Every channel at mid places the throttle centred.
    Stream st(50);
    for (int i = 0; i < 3; i++)
    {
        for (uint32_t e = 0; e < 400; e += 50)
        {
            feed(st, sticks(kMid, kBack, kMid, kMid, 1));
        }
        for (uint32_t e = 0; e < 400; e += 50)
        {
            feed(st, sticks(kMid, kMid, kMid, kMid, 1));
        }
    }
    TEST_ASSERT_EQUAL_INT(0, st.recognised);
    TEST_ASSERT_FALSE(st.g.inProgress());
}

static void an_invalid_sample_starts_it_again()
{
    Stream st(50);
    hold(st, kMid, 500);
    pump(st);
    pump(st);
    ControlSample lost = sticks(kMid, kMid, kMid, kBack, 1);
    lost.valid = false;
    feed(st, lost);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());

    Stream s2(50);
    hold(s2, kMid, 500);
    pump(s2);
    ControlSample shorter = sticks(kMid, kMid, kMid, kBack, 1);
    shorter.count = 3;
    feed(s2, shorter);
    TEST_ASSERT_EQUAL_UINT8(0, s2.g.progress());
}

static void a_new_epoch_starts_it_again()
{
    // Nothing inferred from the old stream survives it.
    Stream st(50);
    hold(st, kMid, 500);
    pump(st);
    pump(st);
    hold(st, kBack, 200);
    st.epoch = 2;
    hold(st, kBack, 200);
    TEST_ASSERT_FALSE(st.g.inProgress());
    hold(st, kMid, 400);
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());
    TEST_ASSERT_EQUAL_INT(0, st.recognised);
}

// ---- what Setup entry reads ---------------------------------------------------

static void in_progress_from_the_first_pull()
{
    Stream st(50);
    hold(st, kMid, 500);
    TEST_ASSERT_FALSE(st.g.inProgress());
    hold(st, kBack, 50);
    TEST_ASSERT_TRUE(st.g.inProgress());
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());
}

static void abandon_clears_progress_and_a_recognition_not_taken()
{
    Stream st(50);
    hold(st, kMid, 500);
    pump(st);
    st.g.abandon();
    TEST_ASSERT_EQUAL_UINT8(0, st.g.progress());
    TEST_ASSERT_FALSE(st.g.inProgress());

    hold(st, kMid, 100);
    pump(st);
    pump(st);
    pump(st, 400, 300);
    st.g.sample(sticks(kMid, kMid, kMid, kBack, 1), st.t);
    st.g.abandon();
    TEST_ASSERT_FALSE(st.g.takeRecognised());
}

static void a_gesture_survives_the_millis_wrap()
{
    Stream st(50, 0xFFFFFFFFu - 1000);
    hold(st, kMid, 500);
    pump(st);
    pump(st);
    pump(st);
    TEST_ASSERT_EQUAL_INT(1, st.recognised);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(three_pumps_are_recognised_at_20_hz);
    RUN_TEST(three_pumps_are_recognised_at_10_hz);
    RUN_TEST(a_stick_left_back_after_the_third_pull_opens_nothing);
    RUN_TEST(the_third_centred_dwell_must_qualify);
    RUN_TEST(the_dwell_bounds_are_inclusive);
    RUN_TEST(a_flick_under_the_floor_starts_it_again);
    RUN_TEST(a_hold_past_the_ceiling_starts_it_again);
    RUN_TEST(a_short_centred_dwell_starts_it_again);
    RUN_TEST(the_ceiling_runs_without_a_sample);
    RUN_TEST(the_slowest_gesture_the_dwells_allow_is_inside_the_total);
    RUN_TEST(roll_yaw_or_throttle_leaving_rest_starts_it_again);
    RUN_TEST(pitch_pushed_up_is_no_part_of_it);
    RUN_TEST(a_control_check_abandons_on_the_first_roll_sample);
    RUN_TEST(the_thresholds_are_fixed);
    RUN_TEST(a_stick_held_back_since_power_up_starts_nothing);
    RUN_TEST(the_fcs_mid_stick_initialisation_is_not_rest);
    RUN_TEST(an_invalid_sample_starts_it_again);
    RUN_TEST(a_new_epoch_starts_it_again);
    RUN_TEST(in_progress_from_the_first_pull);
    RUN_TEST(abandon_clears_progress_and_a_recognition_not_taken);
    RUN_TEST(a_gesture_survives_the_millis_wrap);
    return UNITY_END();
}
