// Setup-entry feedback on the OSD in RUN: the rejection token (SETUP:ARM,
// SETUP:NOFC, SETUP:LATE) follows SetupEntry's outcome as taken, and the
// gesture's progress (SETUP 1/3 to 3/3) shows over it.

#include <unity.h>

#include "SetupFeedback.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint32_t kStart = 1000;

// Walks a real SetupEntry to its outcome and hands that to the feedback, as
// setupEntryService does.
void decide(SetupEntry &e, SetupFeedback &f, SetupAuthority a, ArmedReading r, bool identified,
            uint32_t at)
{
    uint32_t deadline = 0;
    e.capture(a, at);
    if (e.takeReadingRequest(deadline))
    {
        e.reading(r, identified, at + 50);
    }
    SetupOutcome o;
    TEST_ASSERT_TRUE_MESSAGE(e.takeOutcome(o), "no outcome to show");
    f.outcome(o, at + 50);
}

} // namespace

static void each_rejection_shows_its_token_for_the_hold()
{
    const SetupRejection why[] = {SetupRejection::Armed, SetupRejection::NoFc, SetupRejection::Late};
    const char *const text[] = {"SETUP:ARM", "SETUP:NOFC", "SETUP:LATE"};
    OsdElements e;
    for (uint8_t i = 0; i < 3; i++)
    {
        SetupFeedback f;
        f.outcome({false, why[i]}, kStart);
        TEST_ASSERT_TRUE(f.show(0, kStart, e));
        TEST_ASSERT_EQUAL_STRING(text[i], e.status);
        TEST_ASSERT_TRUE(f.show(0, kStart + SetupFeedback::kRejectionShowMs - 1, e));
        TEST_ASSERT_FALSE(f.show(0, kStart + SetupFeedback::kRejectionShowMs, e));
    }
}

static void nothing_shows_without_a_rejection()
{
    SetupFeedback f;
    OsdElements e;
    TEST_ASSERT_FALSE(f.show(0, kStart, e));
    f.outcome({true, SetupRejection::Late}, kStart);
    TEST_ASSERT_FALSE(f.show(0, kStart, e));
}

static void an_identified_fc_gone_silent_rejects_a_gesture_as_nofc()
{
    // The record would call this silence Silent; the rejection is SETUP:NOFC.
    SetupEntry entry;
    SetupFeedback f;
    OsdElements e;
    entry.begin(kStart);
    decide(entry, f, SetupAuthority::TransmitterGesture, ArmedReading::Unknown, true, kStart + 1000);
    TEST_ASSERT_TRUE(f.show(0, kStart + 1100, e));
    TEST_ASSERT_EQUAL_STRING("SETUP:NOFC", e.status);
}

static void a_local_request_admitted_on_no_fc_shows_nothing()
{
    // The record's NoFc is an admission, not a rejection.
    SetupEntry entry;
    SetupFeedback f;
    OsdElements e;
    entry.begin(kStart);
    decide(entry, f, SetupAuthority::LocalButton, ArmedReading::Unknown, false, kStart + 1000);
    EntryRecord r;
    TEST_ASSERT_TRUE(entry.record(r));
    TEST_ASSERT_EQUAL((int)EntryReading::NoFc, (int)r.reading);
    TEST_ASSERT_FALSE(f.show(0, kStart + 1100, e));
}

static void an_armed_reading_and_a_late_press_show_what_setup_entry_decided()
{
    SetupEntry entry;
    SetupFeedback f;
    OsdElements e;
    entry.begin(kStart);
    decide(entry, f, SetupAuthority::LocalButton, ArmedReading::Armed, true, kStart + 1000);
    TEST_ASSERT_TRUE(f.show(0, kStart + 1100, e));
    TEST_ASSERT_EQUAL_STRING("SETUP:ARM", e.status);

    decide(entry, f, SetupAuthority::LocalButton, ArmedReading::Disarmed, true,
           kStart + SetupEntry::kWindowMs + 1);
    TEST_ASSERT_TRUE(f.show(0, kStart + SetupEntry::kWindowMs + 100, e));
    TEST_ASSERT_EQUAL_STRING("SETUP:LATE", e.status);
}

static void a_gesture_the_window_closed_on_shows_late()
{
    SetupEntry entry;
    SetupFeedback f;
    OsdElements e;
    SetupOutcome o;
    entry.begin(kStart);
    entry.update(kStart + SetupEntry::kWindowMs, true, true);
    TEST_ASSERT_TRUE(entry.takeOutcome(o));
    f.outcome(o, kStart + SetupEntry::kWindowMs);
    TEST_ASSERT_TRUE(f.show(0, kStart + SetupEntry::kWindowMs, e));
    TEST_ASSERT_EQUAL_STRING("SETUP:LATE", e.status);
}

static void a_new_rejection_restarts_the_hold_and_an_acceptance_ends_it()
{
    SetupFeedback f;
    OsdElements e;
    f.outcome({false, SetupRejection::Armed}, kStart);
    f.outcome({false, SetupRejection::NoFc}, kStart + 2000);
    TEST_ASSERT_TRUE(f.show(0, kStart + 4000, e));
    TEST_ASSERT_EQUAL_STRING("SETUP:NOFC", e.status);

    f.outcome({true, SetupRejection::Late}, kStart + 4100);
    TEST_ASSERT_FALSE(f.show(0, kStart + 4100, e));
}

static void the_gesture_shows_over_a_rejection()
{
    SetupFeedback f;
    OsdElements e;
    f.outcome({false, SetupRejection::Armed}, kStart);
    TEST_ASSERT_TRUE(f.show(1, kStart + 100, e));
    TEST_ASSERT_EQUAL_STRING("SETUP 1/3", e.status);
    TEST_ASSERT_TRUE(f.show(0, kStart + 200, e));
    TEST_ASSERT_EQUAL_STRING("SETUP:ARM", e.status);

    SetupFeedback g;
    TEST_ASSERT_TRUE(g.show(3, kStart, e));
    TEST_ASSERT_EQUAL_STRING("SETUP 3/3", e.status);
}

static void an_ended_hold_stays_ended_across_the_millis_wrap()
{
    SetupFeedback f;
    OsdElements e;
    f.outcome({false, SetupRejection::Late}, 0xFFFFFFFFu - 1000);
    TEST_ASSERT_TRUE(f.show(0, 0xFFFFFFFFu, e));
    TEST_ASSERT_FALSE(f.show(0, SetupFeedback::kRejectionShowMs, e));
    TEST_ASSERT_FALSE(f.show(0, 0xFFFFFFFFu - 500, e));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(each_rejection_shows_its_token_for_the_hold);
    RUN_TEST(nothing_shows_without_a_rejection);
    RUN_TEST(an_identified_fc_gone_silent_rejects_a_gesture_as_nofc);
    RUN_TEST(a_local_request_admitted_on_no_fc_shows_nothing);
    RUN_TEST(an_armed_reading_and_a_late_press_show_what_setup_entry_decided);
    RUN_TEST(a_gesture_the_window_closed_on_shows_late);
    RUN_TEST(a_new_rejection_restarts_the_hold_and_an_acceptance_ends_it);
    RUN_TEST(the_gesture_shows_over_a_rejection);
    RUN_TEST(an_ended_hold_stays_ended_across_the_millis_wrap);
    return UNITY_END();
}
