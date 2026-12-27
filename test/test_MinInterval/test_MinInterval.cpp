#include <stdint.h>

#include <unity.h>

#include "ControlEvaluator.h"
#include "MinInterval.h"
#include "StableLevel.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint32_t kMs = MinInterval::kDefaultMs;

void the_default_interval_is_400_ms_and_a_control_takes_it()
{
    TEST_ASSERT_EQUAL_UINT32(400, kMs);
    TEST_ASSERT_EQUAL_UINT32(kMs, ControlEvaluator::Config().minIntervalMs);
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

    TEST_ASSERT_FALSE(spacing.admit(1000 + kMs - 1));
    TEST_ASSERT_TRUE(spacing.admit(1000 + kMs));

    TEST_ASSERT_FALSE(spacing.admit(1000 + 2 * kMs - 1));
    TEST_ASSERT_TRUE(spacing.admit(1000 + 2 * kMs));
}

void the_interval_holds_across_a_wrap_of_the_millisecond_clock()
{
    const uint32_t first = UINT32_MAX - 99;
    MinInterval spacing;
    TEST_ASSERT_TRUE(spacing.admit(first));

    TEST_ASSERT_FALSE(spacing.admit(UINT32_MAX));

    TEST_ASSERT_EQUAL_UINT32(kMs - 100, first + kMs);
    TEST_ASSERT_FALSE(spacing.admit(first + kMs - 1));
    TEST_ASSERT_TRUE(spacing.admit(first + kMs));
}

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

struct Press
{
    StableLevel<bool> level;
    MinInterval spacing;
};

bool pressAt(Press &pb, uint32_t at)
{
    pb.level.update(false, true);
    pb.level.update(false, true);
    pb.level.update(true, true);
    return pb.level.update(true, true) && pb.spacing.admit(at);
}

void a_press_one_millisecond_inside_the_interval_is_discarded()
{
    Press pb;
    TEST_ASSERT_TRUE(pressAt(pb, 1000));
    TEST_ASSERT_FALSE(pressAt(pb, 1000 + kMs - 1));
}

void a_press_whose_second_sample_is_at_the_interval_is_emitted()
{
    Press pb;
    TEST_ASSERT_TRUE(pressAt(pb, 1000));
    TEST_ASSERT_TRUE(pressAt(pb, 1000 + kMs));
}

} // namespace

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_default_interval_is_400_ms_and_a_control_takes_it);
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
