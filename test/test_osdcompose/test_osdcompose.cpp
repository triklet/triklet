#include <string.h>
#include <unity.h>

#include "CameraTruth.h"
#include "OsdCompose.h"
#include "SetupFeedback.h"
#include "TextCopy.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint32_t kStart = 1000;

OsdView recording(const char *name)
{
    OsdView v;
    copyBounded(v.name, name, kOsdNameChars);
    v.mode = CameraMode::Video;
    v.recording = true;
    v.recordingSeconds = 65;
    return v;
}

OsdComposeInputs inputs(OsdViewMode mode, const OsdView &camera)
{
    OsdComposeInputs in;
    in.mode = mode;
    in.camera = camera;
    return in;
}

void askFeedback(OsdComposeInputs &in, SetupFeedback &f, uint8_t pumps, uint32_t now)
{
    in.feedbackShows = f.show(pumps, now, in.feedback);
}

} // namespace

static void setup_shows_the_camera_s_normal_truth_as_run_does()
{
    OsdElements setup;
    osdCompose(inputs(OsdViewMode::Setup, recording("FRNT")), setup);
    OsdElements run;
    osdCompose(inputs(OsdViewMode::Run, recording("FRNT")), run);

    TEST_ASSERT_EQUAL_STRING(run.status, setup.status);
    TEST_ASSERT_EQUAL_STRING(run.media, setup.media);
    TEST_ASSERT_EQUAL_STRING("FRNT REC 01:05", setup.status);
}

static void boot_shows_nothing_at_all()
{
    OsdElements e;
    osdCompose(inputs(OsdViewMode::Boot, recording("FRNT")), e);
    TEST_ASSERT_EQUAL_STRING("", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
}

static void run_shows_the_camera_where_the_feedback_is_silent()
{
    SetupFeedback f;
    OsdComposeInputs in = inputs(OsdViewMode::Run, recording("FRNT"));
    askFeedback(in, f, 0, kStart);
    TEST_ASSERT_FALSE(in.feedbackShows);

    OsdElements e;
    osdCompose(in, e);
    OsdElements direct;
    osdFormat(recording("FRNT"), direct);
    TEST_ASSERT_EQUAL_STRING(direct.status, e.status);
    TEST_ASSERT_EQUAL_STRING(direct.media, e.media);

    in.feedbackShows = true;
    osdFormatSetupRejection(OsdSetupRejection::Armed, in.feedback);
    osdCompose(in, e);
    in.feedbackShows = false;
    osdCompose(in, e);
    TEST_ASSERT_EQUAL_STRING(direct.status, e.status);
}

static void a_rejection_takes_both_elements_from_the_camera_in_run()
{
    SetupFeedback f;
    f.outcome({false, SetupRejection::Armed}, kStart);

    OsdComposeInputs in = inputs(OsdViewMode::Run, recording("FRNT"));
    askFeedback(in, f, 0, kStart);
    TEST_ASSERT_TRUE(in.feedbackShows);

    OsdElements e;
    osdCompose(in, e);
    TEST_ASSERT_EQUAL_STRING("SETUP:ARM", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
}

static void the_feedback_never_takes_the_elements_in_setup()
{
    SetupFeedback f;
    f.outcome({false, SetupRejection::Late}, kStart);

    OsdComposeInputs in = inputs(OsdViewMode::Setup, recording("FRNT"));
    askFeedback(in, f, 0, kStart);
    TEST_ASSERT_TRUE(in.feedbackShows);

    OsdElements e;
    osdCompose(in, e);
    OsdElements direct;
    osdFormat(recording("FRNT"), direct);
    TEST_ASSERT_EQUAL_STRING(direct.status, e.status);
}

static void a_bridge_with_no_camera_shows_offline_in_run()
{
    CameraTruth truth;
    OsdView none;
    cameraOsdView(truth, nullptr, none);

    OsdElements e;
    osdCompose(inputs(OsdViewMode::Run, none), e);
    TEST_ASSERT_EQUAL_STRING("OFFLINE", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);

    osdCompose(inputs(OsdViewMode::Setup, none), e);
    TEST_ASSERT_EQUAL_STRING("OFFLINE", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
}

static void a_turned_off_camera_function_is_blank_and_not_offline_in_run()
{
    CameraTruth truth;
    OsdView none;
    cameraOsdView(truth, nullptr, none);

    OsdComposeInputs in = inputs(OsdViewMode::Run, none);
    in.cameraFunctionOff = true;
    OsdElements e;
    osdCompose(in, e);
    TEST_ASSERT_EQUAL_STRING("", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);

    SetupFeedback f;
    askFeedback(in, f, 2, kStart);
    osdCompose(in, e);
    TEST_ASSERT_EQUAL_STRING("SETUP 2/3", e.status);

    OsdComposeInputs s = inputs(OsdViewMode::Setup, recording("FRNT"));
    s.cameraFunctionOff = true;
    osdCompose(s, e);
    TEST_ASSERT_EQUAL_STRING("", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
}

static void the_gesture_s_progress_reaches_the_wire_in_run()
{
    SetupFeedback f;
    OsdComposeInputs in = inputs(OsdViewMode::Run, recording("FRNT"));
    OsdElements e;

    askFeedback(in, f, 2, kStart);
    osdCompose(in, e);
    TEST_ASSERT_EQUAL_STRING("SETUP 2/3", e.status);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(setup_shows_the_camera_s_normal_truth_as_run_does);
    RUN_TEST(boot_shows_nothing_at_all);
    RUN_TEST(run_shows_the_camera_where_the_feedback_is_silent);
    RUN_TEST(a_rejection_takes_both_elements_from_the_camera_in_run);
    RUN_TEST(the_feedback_never_takes_the_elements_in_setup);
    RUN_TEST(a_bridge_with_no_camera_shows_offline_in_run);
    RUN_TEST(the_gesture_s_progress_reaches_the_wire_in_run);
    RUN_TEST(a_turned_off_camera_function_is_blank_and_not_offline_in_run);
    return UNITY_END();
}
