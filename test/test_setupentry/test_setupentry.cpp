// SetupEntry: Setup entry's admission. The 60 s entry window, which gates the
// capture of a request and not the completion of its checks; one arming
// reading per request; the arming rule per authority (the local authorities
// admitted on silence, the stick gesture only on a positive DISARMED); and the
// window-closed (LATE) indication for a gesture the window's close abandons.

#include <stdio.h>
#include <unity.h>

#include "SetupEntry.h"

void setUp() {}
void tearDown() {}

namespace
{

// RUN's start. Not zero, so nothing leans on the clock beginning there.
const uint32_t kStart = 1000;

const SetupAuthority kLocal = SetupAuthority::LocalButton;
const SetupAuthority kHost = SetupAuthority::HostCommand;
const SetupAuthority kGesture = SetupAuthority::TransmitterGesture;

// Captures at `at`, takes the one reading request and answers it.
SetupOutcome admit(SetupEntry &e, SetupAuthority a, ArmedReading r, bool identified,
                   uint32_t at = kStart + 1000)
{
    e.capture(a, at);
    uint32_t deadline = 0;
    TEST_ASSERT_TRUE_MESSAGE(e.takeReadingRequest(deadline), "a capture asked for no reading");
    e.reading(r, identified, at + 50);
    SetupOutcome o = {false, SetupRejection::Late};
    TEST_ASSERT_TRUE_MESSAGE(e.takeOutcome(o), "the reading resolved nothing");
    return o;
}

} // namespace

// ---- every authority against every reading ---------------------------------

static void every_authority_and_reading_resolves_by_the_arming_rule()
{
    struct Cell
    {
        SetupAuthority a;
        ArmedReading r;
        bool identified;
        bool accepted;
        SetupRejection why; // when rejected
        EntryReading rec;   // when accepted
    };
    const Cell cells[] = {
        {kLocal, ArmedReading::Disarmed, true, true, SetupRejection::Late, EntryReading::Disarmed},
        {kLocal, ArmedReading::Armed, true, false, SetupRejection::Armed, EntryReading::Silent},
        {kLocal, ArmedReading::Unknown, true, true, SetupRejection::Late, EntryReading::Silent},
        {kLocal, ArmedReading::Unknown, false, true, SetupRejection::Late, EntryReading::NoFc},
        {kHost, ArmedReading::Disarmed, true, true, SetupRejection::Late, EntryReading::Disarmed},
        {kHost, ArmedReading::Armed, true, false, SetupRejection::Armed, EntryReading::Silent},
        {kHost, ArmedReading::Unknown, true, true, SetupRejection::Late, EntryReading::Silent},
        {kHost, ArmedReading::Unknown, false, true, SetupRejection::Late, EntryReading::NoFc},
        {kGesture, ArmedReading::Disarmed, true, true, SetupRejection::Late, EntryReading::Disarmed},
        {kGesture, ArmedReading::Armed, true, false, SetupRejection::Armed, EntryReading::Silent},
        {kGesture, ArmedReading::Unknown, true, false, SetupRejection::NoFc, EntryReading::Silent},
        {kGesture, ArmedReading::Unknown, false, false, SetupRejection::NoFc, EntryReading::Silent},
    };
    for (unsigned i = 0; i < sizeof cells / sizeof cells[0]; i++)
    {
        const Cell &c = cells[i];
        char msg[24];
        snprintf(msg, sizeof msg, "cell %u", i);

        SetupEntry e;
        e.begin(kStart);
        const SetupOutcome o = admit(e, c.a, c.r, c.identified);
        TEST_ASSERT_EQUAL_MESSAGE(c.accepted, o.accepted, msg);
        if (c.accepted)
        {
            EntryRecord rec;
            TEST_ASSERT_TRUE_MESSAGE(e.record(rec), msg);
            TEST_ASSERT_EQUAL_MESSAGE((int)c.rec, (int)rec.reading, msg);
            TEST_ASSERT_EQUAL_MESSAGE((int)c.a, (int)rec.authority, msg);
            TEST_ASSERT_EQUAL_MESSAGE((int)SetupEntry::State::Accepted, (int)e.state(), msg);
        }
        else
        {
            TEST_ASSERT_EQUAL_MESSAGE((int)c.why, (int)o.reason, msg);
            TEST_ASSERT_EQUAL_MESSAGE((int)SetupEntry::State::Eligible, (int)e.state(), msg);
        }
    }
}

// ---- one request at a time, one reading each -------------------------------

static void the_reading_request_carries_the_authoritys_bound()
{
    const SetupAuthority local[] = {kLocal, kHost};
    for (SetupAuthority a : local)
    {
        SetupEntry e;
        e.begin(kStart);
        e.capture(a, kStart + 5000);
        uint32_t deadline = 0;
        TEST_ASSERT_TRUE(e.takeReadingRequest(deadline));
        TEST_ASSERT_EQUAL_UINT32(kStart + 5000 + 2000, deadline);
    }

    SetupEntry e;
    e.begin(kStart);
    e.capture(kGesture, kStart + 5000);
    uint32_t deadline = 0;
    TEST_ASSERT_TRUE(e.takeReadingRequest(deadline));
    TEST_ASSERT_EQUAL_UINT32(kStart + 5000 + 60000, deadline);
}

static void one_reading_request_per_captured_request_and_none_otherwise()
{
    SetupEntry e;
    e.begin(kStart);
    uint32_t d = 0;
    SetupOutcome o;
    TEST_ASSERT_FALSE_MESSAGE(e.takeReadingRequest(d), "a reading was asked with nothing captured");

    TEST_ASSERT_TRUE(e.capture(kLocal, kStart + 100));
    TEST_ASSERT_TRUE(e.takeReadingRequest(d));
    TEST_ASSERT_FALSE_MESSAGE(e.takeReadingRequest(d), "one capture asked for two readings");

    // A capture while another validates is dropped and counted -- but it was
    // in time, and BOOT_SETUP's reply says so.
    TEST_ASSERT_TRUE(e.capture(kHost, kStart + 200));
    TEST_ASSERT_FALSE(e.takeReadingRequest(d));
    TEST_ASSERT_EQUAL_UINT32(1, e.droppedCaptures());

    // A rejection leaves the window to the next request, which asks its own.
    e.reading(ArmedReading::Armed, true, kStart + 300);
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_FALSE(o.accepted);
    e.capture(kGesture, kStart + 400);
    TEST_ASSERT_TRUE(e.takeReadingRequest(d));
    e.reading(ArmedReading::Disarmed, true, kStart + 500);
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_TRUE(o.accepted);

    // After an acceptance a capture is not validated, counted or answered.
    TEST_ASSERT_TRUE(e.capture(kLocal, kStart + 600));
    TEST_ASSERT_FALSE(e.takeReadingRequest(d));
    TEST_ASSERT_FALSE(e.takeOutcome(o));
    TEST_ASSERT_EQUAL_UINT32(1, e.droppedCaptures());
}

static void a_reading_nobody_asked_for_is_ignored()
{
    SetupEntry e;
    SetupOutcome o;
    e.begin(kStart);
    e.reading(ArmedReading::Disarmed, true, kStart + 50);
    TEST_ASSERT_FALSE(e.takeOutcome(o));

    // Captured but not yet asked: the reading cannot be this request's.
    e.capture(kLocal, kStart + 100);
    e.reading(ArmedReading::Disarmed, true, kStart + 150);
    TEST_ASSERT_FALSE(e.takeOutcome(o));
    TEST_ASSERT_EQUAL((int)SetupEntry::State::Validating, (int)e.state());
}

static void a_capture_before_run_begins_is_nothing()
{
    SetupEntry e;
    uint32_t d;
    SetupOutcome o;
    e.capture(kLocal, 0);
    TEST_ASSERT_FALSE(e.takeReadingRequest(d));
    TEST_ASSERT_FALSE(e.takeOutcome(o));
    TEST_ASSERT_FALSE(e.gestureMayRun());
}

// ---- the window gates capture, not completion ------------------------------

static void a_request_captured_inside_the_window_completes_after_it_closes()
{
    SetupEntry e;
    e.begin(kStart);
    e.capture(kGesture, kStart + 59900);
    uint32_t d;
    TEST_ASSERT_TRUE(e.takeReadingRequest(d));

    e.update(kStart + 60000, true, false);
    e.update(kStart + 60500, true, false);
    TEST_ASSERT_EQUAL((int)SetupEntry::State::Validating, (int)e.state());

    e.reading(ArmedReading::Disarmed, true, kStart + 60800);
    SetupOutcome o;
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_TRUE(o.accepted);
    EntryRecord rec;
    TEST_ASSERT_TRUE(e.record(rec));
    TEST_ASSERT_EQUAL_UINT32(59900, rec.capturedMs);
}

static void a_request_captured_once_the_window_has_closed_is_late_and_unvalidated()
{
    const uint32_t after[] = {60000, 60100};
    for (uint32_t at : after)
    {
        SetupEntry e;
        e.begin(kStart);
        TEST_ASSERT_FALSE_MESSAGE(e.capture(kLocal, kStart + at), "a late capture was reported in time");
        uint32_t d;
        TEST_ASSERT_FALSE_MESSAGE(e.takeReadingRequest(d), "a late request was validated");
        SetupOutcome o;
        TEST_ASSERT_TRUE(e.takeOutcome(o));
        TEST_ASSERT_FALSE(o.accepted);
        TEST_ASSERT_EQUAL((int)SetupRejection::Late, (int)o.reason);
        TEST_ASSERT_EQUAL((int)SetupEntry::State::Locked, (int)e.state());
    }
}

static void the_window_closes_by_the_clock_alone()
{
    SetupEntry e;
    SetupOutcome o;
    e.begin(kStart);
    e.update(kStart + 59999, true, false);
    TEST_ASSERT_EQUAL((int)SetupEntry::State::Eligible, (int)e.state());
    e.update(kStart + 60000, true, false);
    TEST_ASSERT_EQUAL((int)SetupEntry::State::Locked, (int)e.state());
    TEST_ASSERT_FALSE_MESSAGE(e.takeOutcome(o), "a close with no gesture in progress was shown");

    // Rejected until the next application start, which begin() stands for.
    TEST_ASSERT_FALSE(e.capture(kHost, kStart + 90000));
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_EQUAL((int)SetupRejection::Late, (int)o.reason);
    e.begin(kStart + 100000);
    TEST_ASSERT_EQUAL((int)SetupEntry::State::Eligible, (int)e.state());
}

static void a_rejection_after_the_window_closed_locks()
{
    SetupEntry e;
    e.begin(kStart);
    SetupOutcome o = {true, SetupRejection::Late};
    e.capture(kLocal, kStart + 59500);
    uint32_t d;
    TEST_ASSERT_TRUE(e.takeReadingRequest(d));
    e.update(kStart + 60200, true, false);
    e.reading(ArmedReading::Armed, true, kStart + 60200);
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_FALSE(o.accepted);
    TEST_ASSERT_EQUAL((int)SetupEntry::State::Locked, (int)e.state());
}

// ---- the two bounds --------------------------------------------------------

static void a_local_request_the_fc_does_not_answer_is_admitted_at_two_seconds()
{
    const bool identified[] = {true, false};
    for (bool id : identified)
    {
        SetupEntry e;
        SetupOutcome o;
        uint32_t d;
        e.begin(kStart);
        e.capture(kLocal, kStart + 1000);
        TEST_ASSERT_TRUE(e.takeReadingRequest(d));

        e.update(kStart + 2999, id, false);
        TEST_ASSERT_FALSE(e.takeOutcome(o));
        e.update(kStart + 3000, id, false);
        TEST_ASSERT_TRUE(e.takeOutcome(o));
        TEST_ASSERT_TRUE_MESSAGE(o.accepted, "silence rejected a local request");
        EntryRecord rec;
        TEST_ASSERT_TRUE(e.record(rec));
        TEST_ASSERT_EQUAL((int)(id ? EntryReading::Silent : EntryReading::NoFc), (int)rec.reading);

        // The reading that comes after the bound answers nothing.
        e.reading(ArmedReading::Armed, true, kStart + 3100);
        TEST_ASSERT_FALSE(e.takeOutcome(o));
        TEST_ASSERT_EQUAL((int)SetupEntry::State::Accepted, (int)e.state());
    }
}

static void a_gesture_the_fc_does_not_answer_is_rejected_at_the_windows_length()
{
    SetupEntry e;
    SetupOutcome o;
    uint32_t d;
    e.begin(kStart);
    e.capture(kGesture, kStart + 1000);
    TEST_ASSERT_TRUE(e.takeReadingRequest(d));

    e.update(kStart + 60999, true, false);
    TEST_ASSERT_FALSE(e.takeOutcome(o));
    TEST_ASSERT_EQUAL((int)SetupEntry::State::Validating, (int)e.state());
    e.update(kStart + 61000, true, false);
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_FALSE(o.accepted);
    TEST_ASSERT_EQUAL((int)SetupRejection::NoFc, (int)o.reason);
    TEST_ASSERT_EQUAL((int)SetupEntry::State::Locked, (int)e.state());
}

static void a_validation_that_times_out_never_returns_to_eligible()
{
    // A local timeout admits and a gesture's bound is the window's length, so
    // no second request can be captured behind a reading that never came.
    const SetupAuthority all[] = {kLocal, kHost, kGesture};
    for (SetupAuthority a : all)
    {
        for (uint32_t at = 0; at < SetupEntry::kWindowMs; at += 997)
        {
            SetupEntry e;
            uint32_t deadline = 0;
            e.begin(kStart);
            e.capture(a, kStart + at);
            TEST_ASSERT_TRUE(e.takeReadingRequest(deadline));
            e.update(deadline, true, false);
            TEST_ASSERT_NOT_EQUAL((int)SetupEntry::State::Validating, (int)e.state());
            TEST_ASSERT_NOT_EQUAL_MESSAGE((int)SetupEntry::State::Eligible, (int)e.state(),
                                          "a timed-out validation reopened the window to another request");
        }
    }
}

// ---- the gesture and the window's close ------------------------------------

static void a_gesture_in_progress_when_the_window_closes_is_shown_late()
{
    SetupEntry e;
    SetupOutcome o;
    uint32_t d;
    e.begin(kStart);
    e.update(kStart + 59999, true, true);
    TEST_ASSERT_FALSE(e.takeOutcome(o));

    e.update(kStart + 60000, true, true);
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_FALSE(o.accepted);
    TEST_ASSERT_EQUAL((int)SetupRejection::Late, (int)o.reason);
    TEST_ASSERT_EQUAL((int)SetupEntry::State::Locked, (int)e.state());
    TEST_ASSERT_FALSE_MESSAGE(e.takeReadingRequest(d), "an abandoned gesture asked for a reading");

    e.update(kStart + 60100, true, true);
    TEST_ASSERT_FALSE_MESSAGE(e.takeOutcome(o), "the close was shown twice");
}

static void a_close_during_a_validation_shows_no_late()
{
    // The request in hand decides; a gesture alongside it would only have been
    // a second capture, dropped.
    SetupEntry e;
    SetupOutcome o;
    uint32_t d;
    e.begin(kStart);
    e.capture(kLocal, kStart + 59500);
    TEST_ASSERT_TRUE(e.takeReadingRequest(d));
    e.update(kStart + 60000, true, true);
    TEST_ASSERT_FALSE(e.takeOutcome(o));
    e.reading(ArmedReading::Disarmed, true, kStart + 60100);
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_TRUE(o.accepted);
}

static void the_gesture_is_fed_only_while_a_request_could_still_be_taken()
{
    SetupEntry e;
    uint32_t d;
    TEST_ASSERT_FALSE(e.gestureMayRun());
    e.begin(kStart);
    TEST_ASSERT_TRUE(e.gestureMayRun());
    e.capture(kLocal, kStart + 100);
    TEST_ASSERT_TRUE(e.gestureMayRun());
    TEST_ASSERT_TRUE(e.takeReadingRequest(d));
    e.reading(ArmedReading::Disarmed, true, kStart + 200);
    TEST_ASSERT_FALSE(e.gestureMayRun());

    SetupEntry late;
    late.begin(kStart);
    late.update(kStart + 60000, true, false);
    TEST_ASSERT_FALSE(late.gestureMayRun());
}

static void recognition_and_the_blink_last_while_a_validation_outlives_the_window()
{
    // A request still validating holds the window's blink and the recogniser
    // past the 60 s; its resolution ends both.
    SetupEntry e;
    SetupOutcome o;
    uint32_t d;
    e.begin(kStart);
    e.capture(kLocal, kStart + 59500);
    TEST_ASSERT_TRUE(e.takeReadingRequest(d));
    e.update(kStart + 60500, true, false);
    TEST_ASSERT_TRUE(e.gestureMayRun());
    e.reading(ArmedReading::Armed, true, kStart + 60600);
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_FALSE(o.accepted);
    TEST_ASSERT_FALSE(e.gestureMayRun());
}

static void the_outcome_is_taken_once_and_no_record_before_acceptance()
{
    SetupEntry e;
    SetupOutcome o;
    EntryRecord rec;
    uint32_t d;
    e.begin(kStart);
    TEST_ASSERT_FALSE(e.record(rec));
    e.capture(kHost, kStart + 4200);
    TEST_ASSERT_TRUE(e.takeReadingRequest(d));
    TEST_ASSERT_FALSE(e.record(rec));
    e.reading(ArmedReading::Disarmed, true, kStart + 4300);
    TEST_ASSERT_TRUE(e.takeOutcome(o));
    TEST_ASSERT_FALSE(e.takeOutcome(o));
    TEST_ASSERT_TRUE(e.record(rec));
    TEST_ASSERT_EQUAL_UINT32(4200, rec.capturedMs);
    TEST_ASSERT_EQUAL((int)kHost, (int)rec.authority);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(every_authority_and_reading_resolves_by_the_arming_rule);
    RUN_TEST(the_reading_request_carries_the_authoritys_bound);
    RUN_TEST(one_reading_request_per_captured_request_and_none_otherwise);
    RUN_TEST(a_reading_nobody_asked_for_is_ignored);
    RUN_TEST(a_capture_before_run_begins_is_nothing);
    RUN_TEST(a_request_captured_inside_the_window_completes_after_it_closes);
    RUN_TEST(a_request_captured_once_the_window_has_closed_is_late_and_unvalidated);
    RUN_TEST(the_window_closes_by_the_clock_alone);
    RUN_TEST(a_rejection_after_the_window_closed_locks);
    RUN_TEST(a_local_request_the_fc_does_not_answer_is_admitted_at_two_seconds);
    RUN_TEST(a_gesture_the_fc_does_not_answer_is_rejected_at_the_windows_length);
    RUN_TEST(a_validation_that_times_out_never_returns_to_eligible);
    RUN_TEST(a_gesture_in_progress_when_the_window_closes_is_shown_late);
    RUN_TEST(a_close_during_a_validation_shows_no_late);
    RUN_TEST(the_gesture_is_fed_only_while_a_request_could_still_be_taken);
    RUN_TEST(recognition_and_the_blink_last_while_a_validation_outlives_the_window);
    RUN_TEST(the_outcome_is_taken_once_and_no_record_before_acceptance);
    return UNITY_END();
}
