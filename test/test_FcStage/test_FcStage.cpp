// FcStage: the flight controller's pass through its public functions, over a
// link this file builds as a host would, an FC on the wire and the camera
// stack on the radio double. Each case begins the stage on its own link.

#include <string.h>
#include <unity.h>

#include "CameraStack.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "FakeCameraRadio.h"
#include "FcStage.h"
#include "MemoryBlobStore.h"
#include "MspDeadline.h"
#include "MspWireFc.h"
#include "NoDetails.h"
#include "OwnSources.h"
#include "Qualification.h"
#include "ScriptedKeyStore.h"
#include "StoreSeed.h"
#include "TextCopy.h"
#include "msp_ids.h"

namespace
{

// The standalone's wiring: the link polls the FC for its sample.
struct Host
{
    MspWireFc fc;
    MspClient msp;
    BetaflightControlPoll bfPoll;
    InavControlPoll inavPoll;
    FcLink link;
    uint32_t now;

    Host()
        : fc(), msp(kMspDeadlineMs), bfPoll(msp, kFcPollPeriodMs), inavPoll(msp, kFcPollPeriodMs),
          link(msp, kFcPollPeriodMs, kStandaloneFcFloors, bfPoll, inavPoll), now(0)
    {
    }
};

OsdElements elements(const char *status, const char *media)
{
    OsdElements e;
    copyBounded(e.status, status, kOsdElementChars);
    copyBounded(e.media, media, kOsdElementChars);
    return e;
}

const OsdElements kFeedback = elements("HOLD", "SET");

void bootCameraStack(bool cameraFunction)
{
    static ConfigRuntime off;
    static ConfigRuntime on;
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    PairSet none;
    ConfigDocument doc = ConfigDefaults::make(none);
    doc.bridge.cameraFunction = cameraFunction;
    TEST_ASSERT_TRUE(seedInService(none, doc));
    ConfigRuntime &runtime = cameraFunction ? on : off;
    runtime.begin();
    cameraStackBegin(runtime);
}

// One pass as the standalone runs it: the stage first, the show last.
void pass(uint32_t &now, const OsdElements *feedback, bool osdSend = true, bool updating = false,
          OsdViewMode mode = OsdViewMode::Run)
{
    now += 1;
    fcStageUpdate(now, updating, osdSend);
    fcStageShow(mode, feedback);
}

void run(uint32_t &now, uint32_t ms, const OsdElements *feedback, bool osdSend = true, bool updating = false)
{
    const uint32_t until = now + ms;
    while (now < until)
    {
        pass(now, feedback, osdSend, updating);
    }
}

// Passes until done() holds, at most limit of them.
template <typename Done>
void passUntil(uint32_t &now, uint32_t limit, Done done)
{
    for (uint32_t i = 0; i < limit && !done(); i++)
    {
        pass(now, &kFeedback);
    }
}

bool sameElements(const OsdElements &a, const OsdElements &b)
{
    return strcmp(a.status, b.status) == 0 && strcmp(a.media, b.media) == 0;
}

void betaflightShowing(Host &h)
{
    fcStageBegin(h.link, true);
    h.fc.beBetaflight(25, 12, 5);
    passUntil(h.now, 5000, [&] { return h.link.qualified() && strcmp(h.fc.bfMessage(1), "SET") == 0; });
    TEST_ASSERT_TRUE_MESSAGE(h.link.qualified(), "the Betaflight host did not qualify");
}

} // namespace

void setUp()
{
    mspWire = MspWire();
    bootCameraStack(true);
}
void tearDown() {}

static void an_identified_betaflight_shows_the_elements_last_shown()
{
    Host h;
    betaflightShowing(h);

    TEST_ASSERT_EQUAL_STRING("HOLD", h.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING("SET", h.fc.bfMessage(1));
    TEST_ASSERT_TRUE(sameElements(kFeedback, fcStageElements()));
    TEST_ASSERT_TRUE(fcStageLink().everIdentified());
}

static void the_pass_has_one_sample_for_every_reader()
{
    Host h;
    const uint16_t rc[] = {1500, 1500, 1000, 1500, 2000};
    h.fc.setRc(rc, 5);
    betaflightShowing(h);

    ControlSample first;
    passUntil(h.now, 1000, [&] { return fcStagePassSample(first); });
    ControlSample second;
    TEST_ASSERT_TRUE(fcStagePassSample(second));
    TEST_ASSERT_EQUAL_UINT16(2000, first.values[4]);
    TEST_ASSERT_EQUAL_UINT16_ARRAY(first.values, second.values, first.count);

    // The next pass is well inside the poll period.
    pass(h.now, &kFeedback);
    TEST_ASSERT_FALSE(fcStagePassSample(second));
}

static void an_update_holding_the_session_asks_the_fc_nothing_and_has_no_sample()
{
    Host h;
    betaflightShowing(h);
    h.fc.resetCounts();

    run(h.now, 1000, &kFeedback, true, true);
    ControlSample s;
    TEST_ASSERT_FALSE(fcStagePassSample(s));
    TEST_ASSERT_EQUAL_UINT8(0, h.fc.historyLength());
}

static void setup_shows_the_camera_view_and_not_the_feedback()
{
    Host h;
    betaflightShowing(h);

    pass(h.now, nullptr);
    const OsdElements view = fcStageElements();
    pass(h.now, &kFeedback, true, false, OsdViewMode::Setup);
    TEST_ASSERT_TRUE(sameElements(view, fcStageElements()));
    TEST_ASSERT_FALSE(sameElements(kFeedback, fcStageElements()));
}

static void boot_shows_nothing()
{
    Host h;
    betaflightShowing(h);

    pass(h.now, &kFeedback, true, false, OsdViewMode::Boot);
    TEST_ASSERT_EQUAL_STRING("", fcStageElements().status);
    TEST_ASSERT_EQUAL_STRING("", fcStageElements().media);
}

static void the_preference_turned_off_blanks_both_slots_once()
{
    Host h;
    betaflightShowing(h);

    run(h.now, 1000, &kFeedback, false);
    TEST_ASSERT_EQUAL_STRING(" ", h.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING(" ", h.fc.bfMessage(1));
    const uint32_t writes = h.fc.bfMessageWrites(0) + h.fc.bfMessageWrites(1);

    run(h.now, 1000, &kFeedback, false);
    TEST_ASSERT_EQUAL_UINT32(writes, h.fc.bfMessageWrites(0) + h.fc.bfMessageWrites(1));
}

static void a_boot_with_the_preference_off_writes_nothing()
{
    Host h;
    fcStageBegin(h.link, false);
    h.fc.beBetaflight(25, 12, 5);
    run(h.now, 3000, &kFeedback, false);

    TEST_ASSERT_TRUE(h.link.qualified());
    TEST_ASSERT_EQUAL_UINT32(0, h.fc.requestCount(MSP2_SET_TEXT));
}

static void with_the_camera_function_off_the_view_is_blank_and_the_feedback_shows()
{
    bootCameraStack(false);
    Host h;
    betaflightShowing(h);

    pass(h.now, nullptr);
    TEST_ASSERT_EQUAL_STRING("", fcStageElements().status);
    pass(h.now, &kFeedback);
    TEST_ASSERT_TRUE(sameElements(kFeedback, fcStageElements()));
}

static void a_link_with_its_own_sources_gets_its_sample_and_its_osd_with_no_poll()
{
    OwnSourcesLink r(kMspDeadlineMs);
    fcStageBegin(r.link, true);
    r.fc.beInav(8, 0, 1);
    r.fc.setInavArmingFlags(0);
    r.input.isQualified = true;

    char text[16] = "";
    passUntil(r.now, 5000, [&] {
        r.fc.inavElementText(1, text);
        return strcmp(text, "SET            ") == 0;
    });
    TEST_ASSERT_EQUAL_STRING("SET            ", text);
    r.fc.inavElementText(0, text);
    TEST_ASSERT_EQUAL_STRING("HOLD           ", text);

    r.input.next.values[0] = 1234;
    r.input.next.count = 1;
    r.input.next.valid = true;
    r.input.pending = true;
    pass(r.now, &kFeedback);
    ControlSample s;
    TEST_ASSERT_TRUE(fcStagePassSample(s));
    TEST_ASSERT_EQUAL_UINT16(1234, s.values[0]);
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RC));
}

int main()
{
    cameraStackRadioBegin(0, 0);
    UNITY_BEGIN();
    RUN_TEST(an_identified_betaflight_shows_the_elements_last_shown);
    RUN_TEST(the_pass_has_one_sample_for_every_reader);
    RUN_TEST(an_update_holding_the_session_asks_the_fc_nothing_and_has_no_sample);
    RUN_TEST(setup_shows_the_camera_view_and_not_the_feedback);
    RUN_TEST(boot_shows_nothing);
    RUN_TEST(the_preference_turned_off_blanks_both_slots_once);
    RUN_TEST(a_boot_with_the_preference_off_writes_nothing);
    RUN_TEST(with_the_camera_function_off_the_view_is_blank_and_the_feedback_shows);
    RUN_TEST(a_link_with_its_own_sources_gets_its_sample_and_its_osd_with_no_poll);
    return UNITY_END();
}
