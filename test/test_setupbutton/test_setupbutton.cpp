// The Setup button's press, the physical Setup-entry authority: ExpressLRS's
// button timing cut to one action. Samples arrive kSampleMs apart, as
// devButton's timeout() reads the pin.

#include <unity.h>

#include "SetupButton.h"

void setUp() {}
void tearDown() {}

static const uint32_t kS = SetupButton::kSampleMs;

// Feeds `count` samples of one level from `t`, kS apart; returns how many
// fired and leaves `t` at the next sample's time.
static int feed(SetupButton &b, bool asserted, int count, uint32_t &t)
{
    int fired = 0;
    for (int i = 0; i < count; i++, t += kS)
    {
        fired += b.update(asserted, t) ? 1 : 0;
    }
    return fired;
}

static void a_press_fires_once_on_the_sample_that_spans_the_press_time()
{
    SetupButton b;
    TEST_ASSERT_FALSE(b.update(true, 0));
    TEST_ASSERT_FALSE(b.update(true, kS));
    TEST_ASSERT_TRUE(b.update(true, 2 * kS));

    uint32_t t = 3 * kS;
    TEST_ASSERT_EQUAL_INT(0, feed(b, true, 400, t)); // held for ten seconds more
}

static void a_contact_shorter_than_a_press_makes_no_request()
{
    SetupButton b;
    uint32_t t = 0;
    TEST_ASSERT_EQUAL_INT(0, feed(b, true, 2, t));
    TEST_ASSERT_EQUAL_INT(0, feed(b, false, 2, t));
    TEST_ASSERT_EQUAL_INT(0, feed(b, true, 2, t));
    TEST_ASSERT_EQUAL_INT(0, feed(b, false, 10, t));
}

static void one_released_sample_inside_a_press_is_a_bounce()
{
    SetupButton b;
    TEST_ASSERT_FALSE(b.update(true, 0));
    TEST_ASSERT_FALSE(b.update(false, kS));
    TEST_ASSERT_TRUE(b.update(true, 2 * kS)); // timed from the first contact
}

static void the_next_press_needs_a_release_of_two_samples()
{
    SetupButton b;
    uint32_t t = 0;
    TEST_ASSERT_EQUAL_INT(1, feed(b, true, 3, t));

    TEST_ASSERT_EQUAL_INT(0, feed(b, false, 1, t));
    TEST_ASSERT_EQUAL_INT(0, feed(b, true, 10, t)); // the same press, bounced

    TEST_ASSERT_EQUAL_INT(0, feed(b, false, 2, t));
    TEST_ASSERT_FALSE(b.update(true, t));
    TEST_ASSERT_FALSE(b.update(true, t + kS));
    TEST_ASSERT_TRUE(b.update(true, t + 2 * kS));
}

static void a_button_already_held_at_the_first_sample_is_a_press()
{
    // A button still held when RUN begins is authority 1 captured at
    // the start of the window. Nothing distinguishes it from a fresh press.
    // Held through the reset on a target whose button is GPIO0, the ROM
    // bootloader runs instead and no application sees it.
    SetupButton b;
    TEST_ASSERT_FALSE(b.update(true, 1000));
    TEST_ASSERT_FALSE(b.update(true, 1000 + kS));
    TEST_ASSERT_TRUE(b.update(true, 1000 + 2 * kS));
}

static void the_press_is_timed_not_counted()
{
    // A late pass still needs the press time, and two samples spanning it are
    // enough.
    SetupButton b;
    TEST_ASSERT_FALSE(b.update(true, 0));
    TEST_ASSERT_FALSE(b.update(true, SetupButton::kPressMs - 1));
    TEST_ASSERT_TRUE(b.update(true, SetupButton::kPressMs));

    SetupButton late;
    TEST_ASSERT_FALSE(late.update(true, 0));
    TEST_ASSERT_TRUE(late.update(true, 200));
}

static void a_press_survives_the_millis_wrap()
{
    SetupButton b;
    const uint32_t t0 = 0xFFFFFFFFu - kS;
    TEST_ASSERT_FALSE(b.update(true, t0));
    TEST_ASSERT_FALSE(b.update(true, t0 + kS));
    TEST_ASSERT_TRUE(b.update(true, t0 + 2 * kS));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_press_fires_once_on_the_sample_that_spans_the_press_time);
    RUN_TEST(a_contact_shorter_than_a_press_makes_no_request);
    RUN_TEST(one_released_sample_inside_a_press_is_a_bounce);
    RUN_TEST(the_next_press_needs_a_release_of_two_samples);
    RUN_TEST(a_button_already_held_at_the_first_sample_is_a_press);
    RUN_TEST(the_press_is_timed_not_counted);
    RUN_TEST(a_press_survives_the_millis_wrap);
    return UNITY_END();
}
