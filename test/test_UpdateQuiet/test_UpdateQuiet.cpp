// No byte is written before the radio is quiet, waited for within
// its allowance. The candidate held on the warning is test_update's.

#include <unity.h>

#include "RadioQuiet.h"

namespace
{

void a_quiet_radio_is_ready_at_once()
{
    TEST_ASSERT_EQUAL(UpdateQuiet::Ready, updateQuietAfter(0, true));
}

void a_busy_radio_is_waited_for_within_the_allowance()
{
    TEST_ASSERT_EQUAL(UpdateQuiet::Waiting, updateQuietAfter(0, false));
    TEST_ASSERT_EQUAL(UpdateQuiet::Waiting, updateQuietAfter(kUpdateQuietAllowanceMs - 1, false));
}

void a_radio_quiet_as_the_allowance_ends_is_in_time()
{
    TEST_ASSERT_EQUAL(UpdateQuiet::Ready, updateQuietAfter(kUpdateQuietAllowanceMs, true));
}

void a_radio_still_busy_past_the_allowance_is_late()
{
    TEST_ASSERT_EQUAL(UpdateQuiet::Late, updateQuietAfter(kUpdateQuietAllowanceMs, false));
    TEST_ASSERT_EQUAL(UpdateQuiet::Late, updateQuietAfter(kUpdateQuietAllowanceMs + 1, false));
}

} // namespace

void setUp() {}
void tearDown() {}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_quiet_radio_is_ready_at_once);
    RUN_TEST(a_busy_radio_is_waited_for_within_the_allowance);
    RUN_TEST(a_radio_quiet_as_the_allowance_ends_is_in_time);
    RUN_TEST(a_radio_still_busy_past_the_allowance_is_late);
    return UNITY_END();
}
