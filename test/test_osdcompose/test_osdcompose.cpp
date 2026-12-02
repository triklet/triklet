// osdCompose: which view the elements show. What is proved here is the
// ARBITRATION between the sources -- the camera's truth, in RUN and SETUP alike,
// and RUN's feedback -- and not what any of them says: the tokens are test_osdformat's,
// the feedback's own precedence is test_setupfeedback's, and the camera's view
// is test_cameratruth's. A second copy of any of those here would be a second
// place for them to drift.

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

// The inputs as the caller assembles them: a camera view, and the feedback's
// answer taken from a real SetupFeedback rather than hand-set flags.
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

// The controls operate the camera throughout Setup,
// so the pilot sees a press take effect: the recording state reaches the goggles
// exactly as it does in RUN.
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

// BOOT cannot be pumped -- bridgeEnterRun() runs in setup(), before the first
// bridgePump -- so the arm must not invent content that would become behaviour
// if that ever changed. What is pinned is that it decides nothing.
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

    // The composer holds nothing of its own, so a pass where the feedback
    // spoke leaves nothing behind for the pass where it does not.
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
    // Every authority's window has closed by SETUP, so a rejection cannot be
    // live here -- but a stale one must not reach the goggles if it were.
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

// The service composes its camera arm through cameraOsdView with nothing
// selected, so this is what the goggles actually show on an image whose camera
// pump is not built yet. Pinned as CONTENT and not as a length bound: a view
// built by hand here would read VID READY and claim a camera was loaded.
static void a_bridge_with_no_camera_shows_offline_in_run()
{
    CameraTruth truth;
    OsdView none;
    cameraOsdView(truth, nullptr, none);

    OsdElements e;
    osdCompose(inputs(OsdViewMode::Run, none), e);
    TEST_ASSERT_EQUAL_STRING("OFFLINE", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);

    // Setup shows the same bare OFFLINE.
    osdCompose(inputs(OsdViewMode::Setup, none), e);
    TEST_ASSERT_EQUAL_STRING("OFFLINE", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
}

// A RUN whose camera function is off reads BLANK, never OFFLINE -- given the
// very view the service would hand over, the no-camera one that would
// otherwise collapse. The gesture's progress still takes element 1 (Setup
// entry is not affected), and SETUP reads BLANK as RUN does.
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
    // The whole point of showing the gesture while it is recognised: the pilot
    // sees the pumps counted as they are made. This is the path from
    // StickGesture::progress() to the elements.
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
