// The minimum interval at its edges: a command one millisecond inside the
// window is discarded and one at the interval is admitted, the window runs
// from the last admitted command and holds across a wrap of the millisecond
// clock, and a PushButton spaces the second sample of each press.

#include <stdint.h>

#include <unity.h>

#include "MinInterval.h"
#include "PushButton.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint32_t kMs = MinInterval::kDefaultMs;

// The cases below are written against the constant, so its value is stated once.
void the_default_interval_is_400_ms_and_a_push_button_takes_it()
{
    TEST_ASSERT_EQUAL_UINT32(400, kMs);
    TEST_ASSERT_EQUAL_UINT32(kMs, PushButton::kDefaultMinIntervalMs);
}

void a_command_one_millisecond_inside_the_interval_is_discarded()
{
    MinInterval spacing;
    TEST_ASSERT_TRUE(spacing.admit(1000));
    TEST_ASSERT_FALSE(spacing.admit(1000 + kMs - 1));
}

void a_command_at_the_interval_is_admitted()
{
    MinInterval spacing;
    TEST_ASSERT_TRUE(spacing.admit(1000));
    TEST_ASSERT_TRUE(spacing.admit(1000 + kMs));
}

void the_interval_runs_from_the_last_admitted_command()
{
    MinInterval spacing;
    TEST_ASSERT_TRUE(spacing.admit(1000));

    // A discarded command does not restart the window.
    TEST_ASSERT_FALSE(spacing.admit(1000 + kMs - 1));
    TEST_ASSERT_TRUE(spacing.admit(1000 + kMs));

    // An admitted one does.
    TEST_ASSERT_FALSE(spacing.admit(1000 + 2 * kMs - 1));
    TEST_ASSERT_TRUE(spacing.admit(1000 + 2 * kMs));
}

void the_interval_holds_across_a_wrap_of_the_millisecond_clock()
{
    // Admitted 100 ms before the clock wraps, so the window ends 300 ms after it.
    const uint32_t first = UINT32_MAX - 99;
    MinInterval spacing;
    TEST_ASSERT_TRUE(spacing.admit(first));

    // The last millisecond before the wrap: the end of the window has wrapped
    // and the clock has not.
    TEST_ASSERT_FALSE(spacing.admit(UINT32_MAX));

    // Past the wrap, at 299 and at 300.
    TEST_ASSERT_EQUAL_UINT32(kMs - 100, first + kMs);
    TEST_ASSERT_FALSE(spacing.admit(first + kMs - 1));
    TEST_ASSERT_TRUE(spacing.admit(first + kMs));
}

// Untouched for more than half the clock's range: a signed difference reads
// the gap as negative and would discard the command.
void a_command_after_a_gap_of_more_than_24_8_days_is_admitted()
{
    MinInterval spacing;
    TEST_ASSERT_TRUE(spacing.admit(1000));
    TEST_ASSERT_TRUE(spacing.admit(1000 + 0x80000000u));
}

void no_spacing_admits_two_commands_in_the_same_millisecond()
{
    MinInterval none(MinInterval::kNone);
    TEST_ASSERT_TRUE(none.admit(1000));
    TEST_ASSERT_TRUE(none.admit(1000));
}

// One press: a released sample, then the two consecutive samples a press
// needs, the second at `at`. True when the press was emitted.
bool pressAt(PushButton &pb, uint32_t at)
{
    pb.update(false, true, at - 100);
    pb.update(true, true, at - 50);
    return pb.update(true, true, at);
}

void a_press_one_millisecond_inside_the_interval_is_discarded()
{
    PushButton pb;
    TEST_ASSERT_TRUE(pressAt(pb, 1000));
    TEST_ASSERT_FALSE(pressAt(pb, 1000 + kMs - 1));
}

// The spacing is between the samples that emit: the first sample of the second
// press is inside the window and the press is emitted all the same.
void a_press_whose_second_sample_is_at_the_interval_is_emitted()
{
    PushButton pb;
    TEST_ASSERT_TRUE(pressAt(pb, 1000));
    TEST_ASSERT_TRUE(pressAt(pb, 1000 + kMs));
}

} // namespace

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_default_interval_is_400_ms_and_a_push_button_takes_it);
    RUN_TEST(a_command_one_millisecond_inside_the_interval_is_discarded);
    RUN_TEST(a_command_at_the_interval_is_admitted);
    RUN_TEST(the_interval_runs_from_the_last_admitted_command);
    RUN_TEST(the_interval_holds_across_a_wrap_of_the_millisecond_clock);
    RUN_TEST(a_command_after_a_gap_of_more_than_24_8_days_is_admitted);
    RUN_TEST(no_spacing_admits_two_commands_in_the_same_millisecond);
    RUN_TEST(a_press_one_millisecond_inside_the_interval_is_discarded);
    RUN_TEST(a_press_whose_second_sample_is_at_the_interval_is_emitted);
    return UNITY_END();
}
