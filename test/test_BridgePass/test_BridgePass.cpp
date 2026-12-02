// bridgePass over the real stages, with this file as the host: an FC on the
// wire, the camera stack on the radio double with two paired GoPros, and the
// Setup session. The host's three steps log the order they ran in and what
// they could read. The stages are one set of objects per binary and nothing
// leaves Setup, so the cases run in main()'s order as one bridge's history:
// RUN first, Setup last.

#include <string.h>
#include <unity.h>

#include "BridgePass.h"
#include "CameraStack.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "ControlCatalogue.h"
#include "ControlsStage.h"
#include "FakeCameraRadio.h"
#include "FcStage.h"
#include "MemoryBlobStore.h"
#include "MspDeadline.h"
#include "MspWireFc.h"
#include "NullDriver.h"
#include "Qualification.h"
#include "RuntimePersist.h"
#include "ScriptedKeyStore.h"
#include "SetupStage.h"
#include "SnapshotPublish.h"
#include "StoreSeed.h"
#include "TextCopy.h"

namespace
{

const uint32_t kPassMs = 10;
const uint32_t kSpacingMs = PushButton::kDefaultMinIntervalMs;
const uint16_t kLow = 1000;
const uint16_t kHigh = 2000;

uint32_t now = 1000;
BridgeMode mode = BridgeMode::Run; // the host's, as each pass starts
BridgeConfig cfg;                  // the host's document

// The standalone's wiring: the link polls the FC for its sample.
struct Host
{
    MspWireFc fc;
    MspClient msp;
    BetaflightControlPoll bfPoll;
    InavControlPoll inavPoll;
    FcLink link;

    Host()
        : msp(kMspDeadlineMs), bfPoll(msp, kFcPollPeriodMs), inavPoll(msp, kFcPollPeriodMs),
          link(msp, kFcPollPeriodMs, kStandaloneFcFloors, bfPoll, inavPoll)
    {
    }
};

// A GoPro that answers a dial at once and reports Video, not recording, on
// every update while held. One link at a time, to whichever slot was dialled.
struct HeldCamera : NullDriver
{
    CameraLinkState state = CameraLinkState::Idle;
    uint8_t slot = 0;
    bool connectedEvent = false;
    uint8_t reportsDue = 0;
    uint32_t records = 0;

    CameraProtocol protocol() const override { return CameraProtocol::OpenGoPro; }
    AdvertIdentity advertIdentity(const AdvertFacts &) const override
    {
        return AdvertIdentity(CameraMaker::GoPro, CameraModel::GoPro);
    }
    void connect(const CameraRecord &r, uint32_t, bool) override
    {
        slot = r.slot;
        state = CameraLinkState::Connecting;
    }
    void disconnect() override { state = CameraLinkState::Idle; }
    CameraLinkState linkState() const override { return state; }
    bool holds(const CameraRecord &r) const override { return state == CameraLinkState::Connected && r.slot == slot; }
    bool takeLinkEvent(CameraLinkEvent &out) override
    {
        if (!connectedEvent)
        {
            return false;
        }
        connectedEvent = false;
        out = CameraLinkEvent::Connected;
        return true;
    }
    void update(uint32_t) override
    {
        if (state == CameraLinkState::Connecting && slot != 0)
        {
            state = CameraLinkState::Connected;
            connectedEvent = true;
        }
        if (state == CameraLinkState::Connected)
        {
            reportsDue = 3;
        }
    }
    bool takeTelemetry(CameraTelemetry &out) override
    {
        if (reportsDue == 0)
        {
            return false;
        }
        switch (reportsDue--)
        {
        case 3:
            out.field = CameraTelemetry::Field::Mode;
            out.value = (uint32_t)CameraMode::Video;
            break;
        case 2:
            out.field = CameraTelemetry::Field::Recording;
            out.value = 0;
            break;
        default:
            out.field = CameraTelemetry::Field::BatteryPercent;
            out.value = 80;
            break;
        }
        return true;
    }
    bool sendRecord(RecordDecision, uint32_t) override
    {
        records++;
        return true;
    }
    bool sendMode(CameraMode, uint32_t) override { return true; }
};

HeldCamera camera;

// What the host's steps saw in the last pass.
struct Steps
{
    char log[4] = "";
    uint8_t logged = 0;

    bool hadSample = false;
    ControlSample sample;
    uint32_t recordsAtStep = 0;

    bool commandableBeforeOsd = false;
    OsdElements elementsBeforeOsd;

    OsdElements elementsAtServe;
    const SetupSnapshot *published = nullptr;

    void note(char step) { log[logged++] = step; }
};

Steps steps;

// The case's choices for the host's steps.
uint32_t enterSetupAt = 0;
uint8_t runAtHighSample = 0; // counts down; 0 leaves the mode alone
bool feedbackShows = false;
OsdElements feedback;

PairSet twoPaired()
{
    PairSet s;
    for (uint8_t i = 0; i < 2; i++)
    {
        PairRecord &r = s.records[i];
        r.slot = (uint8_t)(i + 1);
        r.model = CameraModel::GoPro;
        r.bondLen = kCameraBondBytes;
        for (uint8_t b = 0; b < kCameraBondBytes; b++)
        {
            r.bond[b] = (uint8_t)(0xB0 + 0x10 * i + b);
        }
    }
    return s;
}

const PairSet kPaired = twoPaired();

BleBond bondOf(uint8_t i)
{
    BleBond b;
    BleBond::unpack(kPaired.records[i].bond, kPaired.records[i].bondLen, b);
    return b;
}

// Record a Trigger on AUX1 and Switch Camera a Trigger on AUX3.
BridgeConfig controls()
{
    BridgeConfig b;
    b.enabledModes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo));
    b.record = controlKindDefaults(ControlKind::Trigger, b.enabledModes, 1);
    b.switchCamera = controlKindDefaults(ControlKind::Trigger, b.enabledModes, 3);
    return b;
}

void pass()
{
    now += kPassMs;
    steps = Steps();
    bridgePass(now, {mode, cfg});
}

void passFor(uint32_t ms)
{
    const uint32_t until = now + ms;
    while ((int32_t)(now - until) < 0)
    {
        pass();
    }
}

template <typename Done>
bool passUntil(uint32_t limit, Done done)
{
    for (uint32_t i = 0; i < limit && !done(); i++)
    {
        pass();
    }
    return done();
}

// The one FC of the whole history.
Host &host()
{
    static Host h;
    return h;
}

void setRc(uint16_t aux1, uint16_t aux3)
{
    const uint16_t rc[] = {1500, 1500, 1000, 1500, aux1, kLow, aux3, 1500};
    host().fc.setRc(rc, 8);
}

// Until `n` samples have carried these positions.
void hold(uint16_t aux1, uint16_t aux3, uint8_t n)
{
    setRc(aux1, aux3);
    uint8_t taken = 0;
    for (uint16_t i = 0; i < 500 && taken < n; i++)
    {
        pass();
        if (steps.hadSample && steps.sample.values[4] == aux1 && steps.sample.values[6] == aux3)
        {
            taken++;
        }
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(n, taken, "the FC did not give the samples");
}

// Every control re-armed and past its spacing, the count cleared.
void settle()
{
    hold(kLow, kLow, 3);
    passFor(kSpacingMs);
    camera.records = 0;
}

bool sameElements(const OsdElements &a, const OsdElements &b)
{
    return strcmp(a.status, b.status) == 0 && strcmp(a.media, b.media) == 0;
}

bool activeIs(uint8_t slot)
{
    const CameraRecord *r = cameraActiveRecord();
    return r != nullptr && r->slot == slot;
}

// Held, reporting, and its view composed.
bool held(uint8_t slot)
{
    return activeIs(slot) && cameraTruth().commandable() && fcStageElements().media[0] != 0;
}

// Held, and the FC lets the controls command it.
bool ready(uint8_t slot)
{
    return held(slot) && host().link.cameraControlPermitted();
}

void boot()
{
    static ConfigRuntime runtime;
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    TEST_ASSERT_TRUE(seedInService(kPaired, ConfigDefaults::make(kPaired)));
    for (uint8_t i = 0; i < 2; i++)
    {
        TEST_ASSERT_TRUE(keys.add(kPaired.records[i].bond, kPaired.records[i].bondLen));
    }
    runtime.begin();
    persistRuntime = &runtime;
    cameraStackBegin(runtime);
    setupStageBegin(runtime);
    fcStageBegin(host().link, true);
}

} // namespace

BridgeMode bridgeHostAfterControls(uint32_t at)
{
    steps.note('A');
    steps.hadSample = fcStagePassSample(steps.sample);
    steps.recordsAtStep = camera.records;
    if (runAtHighSample != 0 && steps.hadSample && steps.sample.values[4] == kHigh && --runAtHighSample == 0)
    {
        mode = BridgeMode::Run;
    }
    if (at == enterSetupAt)
    {
        mode = BridgeMode::Setup;
    }
    return mode;
}

bool bridgeHostBeforeOsd(uint32_t, OsdElements &out)
{
    steps.note('B');
    steps.commandableBeforeOsd = cameraTruth().commandable();
    steps.elementsBeforeOsd = fcStageElements();
    if (feedbackShows)
    {
        out = feedback;
    }
    return feedbackShows;
}

void bridgeHostServe(uint32_t at)
{
    steps.note('S');
    steps.elementsAtServe = fcStageElements();
    if (!setupStageDue(at))
    {
        return;
    }
    SnapshotSources src;
    src.mode = BridgeMode::Setup;
    src.target = "native";
    src.controls = &controlsStageSet();
    const Diagnostics conditions{};
    steps.published = setupStagePublish(at, src, conditions);
}

// SetupApply's Factory Reset verb; no case reaches it.
bool setupFactoryErase()
{
    return true;
}

void setUp() {}
void tearDown() {}

static void a_press_acts_on_the_sample_of_the_pass_it_arrived_in()
{
    boot();
    // Both cameras are heard inside the detection window the first pass opens.
    pass();
    TEST_ASSERT_TRUE(radio.hear(bondOf(0), now + kPassMs));
    TEST_ASSERT_TRUE(radio.hear(bondOf(1), now + kPassMs));
    TEST_ASSERT_TRUE_MESSAGE(passUntil(1000, [] { return ready(1); }),
                             "the first camera was not held");
    cfg = controls();
    settle();

    setRc(kHigh, kLow);
    TEST_ASSERT_TRUE(passUntil(500, [] { return camera.records == 1; }));
    TEST_ASSERT_TRUE(steps.hadSample);
    TEST_ASSERT_EQUAL_UINT16(kHigh, steps.sample.values[4]);
}

static void the_hosts_step_after_the_controls_reads_the_same_sample()
{
    settle();

    setRc(kHigh, kLow);
    TEST_ASSERT_TRUE(passUntil(500, [] { return camera.records == 1; }));
    // The controls had acted when the step read the sample.
    TEST_ASSERT_EQUAL_UINT32(1, steps.recordsAtStep);
    ControlSample after;
    TEST_ASSERT_TRUE(fcStagePassSample(after));
    TEST_ASSERT_EQUAL_UINT16_ARRAY(after.values, steps.sample.values, after.count);
}

// Leaves the bridge in Boot for the next case.
static void a_pass_in_boot_shows_nothing_and_reaches_no_camera()
{
    mode = BridgeMode::Boot;
    settle();

    hold(kHigh, kLow, 3);
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
    TEST_ASSERT_EQUAL_STRING("", fcStageElements().status);
    TEST_ASSERT_EQUAL_STRING("", fcStageElements().media);
}

static void the_controls_run_in_the_mode_the_pass_started_in()
{
    settle();

    // The step returns RUN on the press's own sample: the controls had routed
    // it under Boot already, and the rest of the pass shows RUN's view.
    runAtHighSample = 2;
    setRc(kHigh, kLow);
    TEST_ASSERT_TRUE(passUntil(500, [] { return mode == BridgeMode::Run; }));
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
    TEST_ASSERT_TRUE(fcStageElements().status[0] != 0);

    hold(kHigh, kLow, 3);
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
}

static void the_feedback_shows_in_place_of_the_cameras_elements()
{
    copyBounded(feedback.status, "HOLD", kOsdElementChars);
    copyBounded(feedback.media, "SET", kOsdElementChars);
    feedbackShows = true;
    pass();
    TEST_ASSERT_TRUE(sameElements(feedback, fcStageElements()));

    feedbackShows = false;
    pass();
    TEST_ASSERT_FALSE(sameElements(feedback, fcStageElements()));
    TEST_ASSERT_TRUE(held(1));
}

static void the_saved_osd_preference_reaches_the_writer()
{
    Host &h = host();
    cfg.osdSend = false;
    passFor(1000);
    TEST_ASSERT_EQUAL_STRING(" ", h.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING(" ", h.fc.bfMessage(1));
    const uint32_t writes = h.fc.bfMessageWrites(0) + h.fc.bfMessageWrites(1);
    passFor(1000);
    TEST_ASSERT_EQUAL_UINT32(writes, h.fc.bfMessageWrites(0) + h.fc.bfMessageWrites(1));

    cfg.osdSend = true;
    TEST_ASSERT_TRUE(passUntil(500, [&] { return strcmp(h.fc.bfMessage(0), fcStageElements().status) == 0; }));
}

static void an_update_holding_the_session_asks_nothing_of_the_fc_and_quiets_the_radio()
{
    Host &h = host();
    TEST_ASSERT_TRUE(setupTryEnter(SetupSubstate::FirmwareUpdate));
    pass();
    h.fc.resetCounts();

    passFor(1000);
    TEST_ASSERT_EQUAL_UINT8(0, h.fc.historyLength());
    TEST_ASSERT_FALSE(steps.hadSample);
    TEST_ASSERT_TRUE(cameraStackQuiet());

    setupLeave(SetupSubstate::FirmwareUpdate);
    TEST_ASSERT_TRUE_MESSAGE(passUntil(1000, [] { return ready(1); }),
                             "the camera and the FC did not come back");
}

static void a_switch_made_by_the_controls_is_shown_the_same_pass()
{
    settle();

    setRc(kLow, kHigh);
    TEST_ASSERT_TRUE(passUntil(500, [] { return activeIs(2); }));
    // The settle saw the controls' selection before the show.
    TEST_ASSERT_FALSE(sameElements(steps.elementsBeforeOsd, fcStageElements()));
    TEST_ASSERT_TRUE_MESSAGE(passUntil(500, [] { return held(2); }), "the second camera was not held");
}

static void the_hosts_step_before_the_osd_runs_after_the_settle()
{
    settle();
    const OsdElements view = fcStageElements();

    setRc(kLow, kHigh);
    TEST_ASSERT_TRUE(passUntil(500, [] { return activeIs(1); }));
    // The truth has this pass's selection; the elements are still the last
    // pass's.
    TEST_ASSERT_FALSE(steps.commandableBeforeOsd);
    TEST_ASSERT_TRUE(sameElements(view, steps.elementsBeforeOsd));
    TEST_ASSERT_TRUE_MESSAGE(passUntil(500, [] { return held(1); }), "the first camera was not held");
}

static void the_setup_steps_run_from_the_pass_that_enters_setup()
{
    SetupRequest r;
    r.kind = SetupRequest::Kind::IdentifyCancel;
    setupStageReceive(r);

    pass();
    TEST_ASSERT_EQUAL_STRING("AB", steps.log);
    enterSetupAt = now + kPassMs;
    pass();
    TEST_ASSERT_EQUAL_STRING("ABS", steps.log);
    SetupReply reply;
    TEST_ASSERT_TRUE(setupTakeReply(reply));
    TEST_ASSERT_NOT_NULL(steps.published);
}

static void the_serve_step_runs_last_with_the_pass_shown()
{
    for (uint8_t i = 0; i < 3; i++)
    {
        pass();
        TEST_ASSERT_EQUAL_STRING("ABS", steps.log);
        TEST_ASSERT_TRUE(sameElements(fcStageElements(), steps.elementsAtServe));
    }
}

static void a_removal_made_by_the_session_is_shown_the_same_pass()
{
    TEST_ASSERT_TRUE(held(1));
    const OsdElements view = fcStageElements();
    SetupRequest r;
    r.kind = SetupRequest::Kind::RemoveCamera;
    r.slot = 1;
    setupStageReceive(r);

    pass();
    SetupReply reply;
    TEST_ASSERT_TRUE(setupTakeReply(reply));
    TEST_ASSERT_TRUE(reply.ok());
    TEST_ASSERT_FALSE(activeIs(1));
    TEST_ASSERT_FALSE(sameElements(view, fcStageElements()));
    TEST_ASSERT_NOT_NULL(steps.published);
    TEST_ASSERT_FALSE(steps.published->haveActive && steps.published->active.slot == 1);
}

int main()
{
    radio.driver = &camera;
    cameraStackRadioBegin(0, 0);
    UNITY_BEGIN();
    RUN_TEST(a_press_acts_on_the_sample_of_the_pass_it_arrived_in);
    RUN_TEST(the_hosts_step_after_the_controls_reads_the_same_sample);
    RUN_TEST(a_pass_in_boot_shows_nothing_and_reaches_no_camera);
    RUN_TEST(the_controls_run_in_the_mode_the_pass_started_in);
    RUN_TEST(the_feedback_shows_in_place_of_the_cameras_elements);
    RUN_TEST(the_saved_osd_preference_reaches_the_writer);
    RUN_TEST(an_update_holding_the_session_asks_nothing_of_the_fc_and_quiets_the_radio);
    RUN_TEST(a_switch_made_by_the_controls_is_shown_the_same_pass);
    RUN_TEST(the_hosts_step_before_the_osd_runs_after_the_settle);
    RUN_TEST(the_setup_steps_run_from_the_pass_that_enters_setup);
    RUN_TEST(the_serve_step_runs_last_with_the_pass_shown);
    RUN_TEST(a_removal_made_by_the_session_is_shown_the_same_pass);
    return UNITY_END();
}
