#include <string.h>
#include <unity.h>

#include "OsdFormatter.h"

void setUp() {}
void tearDown() {}

namespace
{

const CameraMode kModes[] = {CameraMode::Video, CameraMode::Photo, CameraMode::Burst, CameraMode::Other};
const OsdWarning kWarnings[] = {OsdWarning::RecStop, OsdWarning::CamErr, OsdWarning::CardFull,
                                OsdWarning::BatLow, OsdWarning::CardLow};

OsdView named(const char *name)
{
    OsdView v;
    strncpy(v.name, name, kOsdNameChars);
    v.name[kOsdNameChars] = 0;
    return v;
}

void assertFits(const OsdElements &e, const char *what)
{
    TEST_ASSERT_TRUE_MESSAGE(strlen(e.status) <= kOsdElementChars, what);
    TEST_ASSERT_TRUE_MESSAGE(strlen(e.media) <= kOsdElementChars, what);
}

void assertUpperAndUnpadded(const char *s)
{
    for (const char *p = s; *p; p++)
    {
        TEST_ASSERT_FALSE_MESSAGE(*p >= 'a' && *p <= 'z', "a lowercase character reached the OSD");
    }
    const size_t n = strlen(s);
    TEST_ASSERT_TRUE_MESSAGE(n == 0 || s[n - 1] != ' ', "an element was padded with trailing spaces");
}

} // namespace

static void the_requirements_own_examples_render_as_written()
{
    OsdElements e;
    OsdView v = named("FRNT");

    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);

    v.recording = true;
    v.recordingSeconds = 83;
    v.batteryValid = true;
    v.batteryPercent = 72;
    v.capacity.valid = true;
    v.capacity.value = 42;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT REC 01:23", e.status);
    TEST_ASSERT_EQUAL_STRING("BAT 72% 42MIN", e.media);

    v.recordingSeconds = 3600 + 23 * 60;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT REC 1H23", e.status);

    v.mode = CameraMode::Photo;
    v.recording = false;
    v.capacity.unit = CameraCapacityUnit::Photos;
    v.capacity.value = 130;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT PHO READY", e.status);
    TEST_ASSERT_EQUAL_STRING("BAT 72% 130PH", e.media);

    v.mode = CameraMode::Burst;
    v.capacity.value = 980;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT BST READY", e.status);
    TEST_ASSERT_EQUAL_STRING("BAT 72% 980PH", e.media);

    v.mode = CameraMode::Other;
    v.capacity.valid = false;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT OTH", e.status);
    TEST_ASSERT_EQUAL_STRING("BAT 72%", e.media);

    v.capacity.valid = true;
    v.warnings = osdWarningBit(OsdWarning::CamErr);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT CAM ERR", e.status);

    v.warnings = osdWarningBit(OsdWarning::BatLow);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT BAT LOW", e.status);

    v.offline = true;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", e.status);
}

static void every_state_token_fits_beside_a_four_character_name()
{
    OsdElements e;
    const char *names[] = {"FRNT", "W", "", "CAM8"};

    for (uint8_t ni = 0; ni < sizeof names / sizeof names[0]; ni++)
    {
        for (uint8_t m = 0; m < sizeof kModes / sizeof kModes[0]; m++)
        {
            OsdView v = named(names[ni]);
            v.mode = kModes[m];
            osdFormat(v, e);
            assertFits(e, "an idle token overflowed element 1");
            assertUpperAndUnpadded(e.status);
        }
        for (uint8_t w = 0; w < sizeof kWarnings / sizeof kWarnings[0]; w++)
        {
            OsdView v = named(names[ni]);
            v.warnings = osdWarningBit(kWarnings[w]);
            osdFormat(v, e);
            assertFits(e, "a warning overflowed element 1");
            assertUpperAndUnpadded(e.status);
        }
        {
            OsdView v = named(names[ni]);
            v.capturing = true;
            osdFormat(v, e);
            assertFits(e, "the capture token overflowed element 1");
            assertUpperAndUnpadded(e.status);
        }
        const uint32_t seconds[] = {0, 59, 599, 3599, 3600, 36000 - 1, 359999, 999 * 3600 + 3599,
                                    0xFFFFFFFFu};
        for (uint8_t si = 0; si < sizeof seconds / sizeof seconds[0]; si++)
        {
            OsdView v = named(names[ni]);
            v.recording = true;
            v.recordingSeconds = seconds[si];
            osdFormat(v, e);
            assertFits(e, "a recording timer overflowed element 1");
            assertUpperAndUnpadded(e.status);
        }
        {
            OsdView v = named(names[ni]);
            v.offline = true;
            osdFormat(v, e);
            assertFits(e, "OFFLINE overflowed");
        }
    }

    const OsdSetupRejection rej[] = {OsdSetupRejection::Armed, OsdSetupRejection::NoFc,
                                     OsdSetupRejection::Late};
    for (uint8_t r = 0; r < sizeof rej / sizeof rej[0]; r++)
    {
        osdFormatSetupRejection(rej[r], e);
        assertFits(e, "a rejection indication overflowed element 1");
        assertUpperAndUnpadded(e.status);
    }
    for (uint8_t n = 1; n <= 3; n++)
    {
        osdFormatGestureProgress(n, e);
        assertFits(e, "the gesture's progress overflowed element 1");
    }
}

static void the_capture_token_outranks_a_warning_but_not_offline()
{
    OsdElements e;

    OsdView v = named("FRNT");
    v.mode = CameraMode::Photo;
    v.capturing = true;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT PHO SHOT", e.status);

    v.warnings = osdWarningBit(OsdWarning::BatLow);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("FRNT PHO SHOT", e.status,
                                     "a warning displaced the capture transient");

    v.offline = true;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", e.status);
}

static void a_delivered_burst_shows_bst_shot()
{
    OsdElements e;

    OsdView v = named("FRNT");
    v.mode = CameraMode::Burst;
    v.capturing = true;
    v.warnings = osdWarningBit(OsdWarning::CardLow);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT BST SHOT", e.status);
    assertFits(e, "BST SHOT overflowed element 1");

    v.capturing = false;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT CARD LOW", e.status);

    v.warnings = 0;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT BST READY", e.status);
}

static void every_media_format_fits_at_its_widest()
{
    OsdElements e;
    OsdView v = named("FRNT");
    v.batteryValid = true;
    v.capacity.valid = true;

    const uint8_t pct[] = {0, 9, 99, 100, 255};
    const uint32_t caps[] = {0, 9, 99, 999, 1000, 59999, 60000, 0xFFFFFFFFu};
    const CameraCapacityUnit units[] = {CameraCapacityUnit::Minutes, CameraCapacityUnit::Photos};

    for (uint8_t p = 0; p < 5; p++)
    {
        for (uint8_t c = 0; c < sizeof caps / sizeof caps[0]; c++)
        {
            for (uint8_t u = 0; u < 2; u++)
            {
                v.batteryPercent = pct[p];
                v.capacity.value = caps[c];
                v.capacity.unit = units[u];
                osdFormat(v, e);
                assertFits(e, "element 2 overflowed");
                assertUpperAndUnpadded(e.media);
            }
        }
    }

    v.batteryPercent = 100;
    v.capacity.value = 999;
    v.capacity.unit = CameraCapacityUnit::Minutes;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("BAT 100% 999MIN", e.media);
    v.capacity.value = 9999;
    v.capacity.unit = CameraCapacityUnit::Photos;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("BAT 100% 9999PH", e.media);
}

static void the_tokens_keep_their_abbreviations_with_a_one_character_name()
{
    OsdElements e;
    OsdView v = named("W");
    v.warnings = osdWarningBit(OsdWarning::CardFull);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("W CARD FULL", e.status);

    v.warnings = 0;
    v.mode = CameraMode::Other;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("W OTH", e.status);

    OsdView none;
    none.offline = true;
    osdFormat(none, e);
    TEST_ASSERT_EQUAL_STRING("OFFLINE", e.status);
}

static void the_name_is_uppercased_whatever_arrives()
{
    OsdElements e;
    OsdView v = named("frNt");
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", e.status);
}

static void warnings_are_arbitrated_most_severe_first_and_never_cycled()
{
    OsdElements e;
    OsdView v = named("FRNT");

    for (uint8_t w = 0; w < 5; w++)
        v.warnings |= osdWarningBit(kWarnings[w]);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT REC STOP", e.status);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT REC STOP", e.status);

    v.warnings &= (uint8_t)~osdWarningBit(OsdWarning::RecStop);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT CAM ERR", e.status);
    v.warnings &= (uint8_t)~osdWarningBit(OsdWarning::CamErr);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT CARD FULL", e.status);
    v.warnings &= (uint8_t)~osdWarningBit(OsdWarning::CardFull);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT BAT LOW", e.status);
    v.warnings &= (uint8_t)~osdWarningBit(OsdWarning::BatLow);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT CARD LOW", e.status);
}

static void a_warning_outranks_the_recording_state_but_not_offline()
{
    OsdElements e;
    OsdView v = named("FRNT");
    v.recording = true;
    v.recordingSeconds = 10;
    v.warnings = osdWarningBit(OsdWarning::CardLow);
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT CARD LOW", e.status);

    v.offline = true;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("FRNT OFFLINE", e.status,
                                     "OFFLINE did not outrank an active warning");
}

static void offline_blanks_element_two_and_hides_the_timer()
{
    OsdElements e;
    OsdView v = named("FRNT");
    v.recording = true;
    v.recordingSeconds = 4000;
    v.batteryValid = true;
    v.batteryPercent = 72;
    v.capacity.valid = true;
    v.capacity.value = 42;
    v.warnings = osdWarningBit(OsdWarning::BatLow);

    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT BAT LOW", e.status);
    TEST_ASSERT_EQUAL_STRING("BAT 72% 42MIN", e.media);

    v.offline = true;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", e.status);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", e.media, "stale media survived the OFFLINE collapse");
}

static void a_field_the_camera_did_not_report_is_omitted_not_estimated()
{
    OsdElements e;
    OsdView v = named("FRNT");

    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("", e.media);

    v.capacity.valid = true;
    v.capacity.value = 42;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("42MIN", e.media);

    v.capacity.valid = false;
    v.batteryValid = true;
    v.batteryPercent = 5;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("BAT 5%", e.media);
}

static void the_rejection_indication_is_the_token_alone()
{
    OsdElements e;
    osdFormat(named("FRNT"), e);

    osdFormatSetupRejection(OsdSetupRejection::Armed, e);
    TEST_ASSERT_EQUAL_STRING("SETUP:ARM", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
    osdFormatSetupRejection(OsdSetupRejection::NoFc, e);
    TEST_ASSERT_EQUAL_STRING("SETUP:NOFC", e.status);
    osdFormatSetupRejection(OsdSetupRejection::Late, e);
    TEST_ASSERT_EQUAL_STRING("SETUP:LATE", e.status);
}

static void the_gesture_progress_is_shown_alone()
{
    OsdElements e;
    osdFormat(named("FRNT"), e);
    osdFormatGestureProgress(2, e);
    TEST_ASSERT_EQUAL_STRING("SETUP 2/3", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
    osdFormatGestureProgress(3, e);
    TEST_ASSERT_EQUAL_STRING("SETUP 3/3", e.status);
}

static void the_timer_switches_to_hours_at_one_hour()
{
    OsdElements e;
    OsdView v;
    v.recording = true;

    v.recordingSeconds = 0;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("REC 00:00", e.status);
    v.recordingSeconds = 3599;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("REC 59:59", e.status);
    v.recordingSeconds = 3600;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("REC 1H00", e.status);
    v.recordingSeconds = 12 * 3600 + 34 * 60 + 56;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("REC 12H34", e.status);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_requirements_own_examples_render_as_written);
    RUN_TEST(every_state_token_fits_beside_a_four_character_name);
    RUN_TEST(the_capture_token_outranks_a_warning_but_not_offline);
    RUN_TEST(a_delivered_burst_shows_bst_shot);
    RUN_TEST(every_media_format_fits_at_its_widest);
    RUN_TEST(the_tokens_keep_their_abbreviations_with_a_one_character_name);
    RUN_TEST(the_name_is_uppercased_whatever_arrives);
    RUN_TEST(warnings_are_arbitrated_most_severe_first_and_never_cycled);
    RUN_TEST(a_warning_outranks_the_recording_state_but_not_offline);
    RUN_TEST(offline_blanks_element_two_and_hides_the_timer);
    RUN_TEST(a_field_the_camera_did_not_report_is_omitted_not_estimated);
    RUN_TEST(the_rejection_indication_is_the_token_alone);
    RUN_TEST(the_gesture_progress_is_shown_alone);
    RUN_TEST(the_timer_switches_to_hours_at_one_hour);
    return UNITY_END();
}
