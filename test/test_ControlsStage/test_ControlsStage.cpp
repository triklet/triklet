// ControlsStage: the controls' pass through its public functions, with this
// file as the host: an FC on the wire or a link with its own sources, the
// camera stack on the radio double holding one GoPro, and the Setup session.
// The stages are one set of objects per binary and nothing leaves Setup, so
// the cases run in main()'s order as one bridge's history: a boot with the
// camera function off, a boot that holds the camera, RUN, and Setup last.
// Each RUN case brings its own FC; Setup's cases share one.

#include <string.h>
#include <unity.h>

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
#include "OwnSources.h"
#include "Qualification.h"
#include "RuntimePersist.h"
#include "ScriptedKeyStore.h"
#include "SetupStage.h"
#include "SnapshotPublish.h"
#include "StoreSeed.h"
#include "msp_ids.h"

namespace
{

const uint32_t kPassMs = 10;
const uint32_t kSpacingMs = PushButton::kDefaultMinIntervalMs;
// Either side of a Trigger's or a Switch's default range and of a two-region
// Selector's boundary.
const uint16_t kLow = 1000;
const uint16_t kHigh = 2000;

// One clock for the whole history: the evaluators' spacing and the camera
// truth's ageing both need it to run forward across cases.
uint32_t now = 1000;
BridgeConfig cfg; // the host's document, handed to the stage every pass
OsdViewMode view = OsdViewMode::Run;
const SetupSnapshot *last = nullptr; // the newest document gathered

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

// A GoPro that answers a dial to a paired slot at once and reports Video, not
// recording, on every update while held. A bind's candidate (slot 0) never
// answers, so a bind runs to its bound. Every command is taken.
struct HeldCamera : NullDriver
{
    CameraLinkState state = CameraLinkState::Idle;
    uint8_t slot = 0;
    bool connectedEvent = false;
    uint8_t reportsDue = 0;

    // What the stage's commands reached the camera with.
    uint32_t records = 0;
    RecordDecision lastRecord = RecordDecision::None;
    uint32_t modes = 0;
    CameraMode lastMode = CameraMode::Other;

    CameraProtocol protocol() const override { return CameraProtocol::OpenGoPro; }
    // Any advertisement reads as a GoPro, so a bind's candidate is served.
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
    // A dial completes on the next pump; a held link reports again on every
    // pump, so the truth never ages out.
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
    // Mode, recording and battery, one field per call.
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
    bool sendRecord(RecordDecision d, uint32_t) override
    {
        records++;
        lastRecord = d;
        return true;
    }
    bool sendMode(CameraMode m, uint32_t) override
    {
        modes++;
        lastMode = m;
        return true;
    }

    void forget()
    {
        records = 0;
        lastRecord = RecordDecision::None;
        modes = 0;
        lastMode = CameraMode::Other;
    }
};

HeldCamera camera;

// The one paired camera: a GoPro in slot 1.
PairSet onePaired()
{
    PairSet s;
    PairRecord &r = s.records[0];
    r.slot = 1;
    r.model = CameraModel::GoPro;
    r.bondLen = kCameraBondBytes;
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
    {
        r.bond[i] = (uint8_t)(0xB0 + i);
    }
    return s;
}

BleBond pairedBond()
{
    const PairSet s = onePaired();
    BleBond b;
    BleBond::unpack(s.records[0].bond, s.records[0].bondLen, b);
    return b;
}

BleBond secondBond()
{
    BleBond b;
    for (uint8_t i = 0; i < 6; i++)
    {
        b.addr[i] = (uint8_t)(0xC0 + i);
    }
    return b;
}

// A power-up with that camera paired. Each boot has its own runtime, which
// the stacks keep a pointer to.
void boot(bool cameraFunction)
{
    static ConfigRuntime off;
    static ConfigRuntime on;
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    const PairSet paired = onePaired();
    ConfigDocument doc = ConfigDefaults::make(paired);
    doc.bridge.cameraFunction = cameraFunction;
    TEST_ASSERT_TRUE(seedInService(paired, doc));
    TEST_ASSERT_TRUE(keys.add(paired.records[0].bond, paired.records[0].bondLen));
    ConfigRuntime &runtime = cameraFunction ? on : off;
    runtime.begin();
    persistRuntime = &runtime;
    cameraStackBegin(runtime);
    setupStageBegin(runtime);
}

// Record a Trigger on AUX1 and nothing else, Video and Photo enabled.
BridgeConfig recordTrigger()
{
    BridgeConfig b;
    b.enabledModes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo));
    b.record = controlKindDefaults(ControlKind::Trigger, b.enabledModes, 1);
    return b;
}

// The publish step as the host runs it, reading the stage's own set.
void publish()
{
    if (!setupStageDue(now))
    {
        return;
    }
    SnapshotSources src;
    src.mode = BridgeMode::Setup;
    src.target = "native";
    src.controls = &controlsStageSet();
    const Diagnostics conditions{};
    const SetupSnapshot *doc = setupStagePublish(now, src, conditions);
    if (doc != nullptr)
    {
        last = doc;
    }
}

// One pass in bridgePass's order, without the host's steps: the FC stage, the
// camera step, the controls, Setup's session, the camera settle, the show,
// then Setup's publish.
void pass()
{
    const bool inSetup = view == OsdViewMode::Setup;
    now += kPassMs;
    fcStageUpdate(now, false, true);
    cameraStackUpdate(now, inSetup, false);
    controlsStageUpdate(now, cfg, view == OsdViewMode::Run);
    if (inSetup)
    {
        ControlSample s;
        setupStageUpdate(now, fcStagePassSample(s) ? &s : nullptr);
    }
    cameraStackSettle(now);
    fcStageShow(view, nullptr);
    if (inSetup)
    {
        publish();
    }
}

void passFor(uint32_t ms)
{
    const uint32_t until = now + ms;
    while ((int32_t)(now - until) < 0)
    {
        pass();
    }
}

// Passes until done() holds, at most limit of them.
template <typename Done>
bool passUntil(uint32_t limit, Done done)
{
    for (uint32_t i = 0; i < limit && !done(); i++)
    {
        pass();
    }
    return done();
}

// Begins the stage on the host's link and waits for camera control.
void standalone(Host &h)
{
    fcStageBegin(h.link, true);
    TEST_ASSERT_TRUE_MESSAGE(passUntil(1000, [&] { return h.link.cameraControlPermitted(); }),
                             "the Betaflight host did not qualify");
}

// Begins the stage on the receiver's link and waits for INAV to identify; the
// input's qualification is the case's to choose.
void receiver(OwnSourcesLink &r, bool qualified)
{
    fcStageBegin(r.link, true);
    r.fc.beInav(8, 0, 1);
    r.fc.setInavArmingFlags(0);
    r.input.isQualified = qualified;
    TEST_ASSERT_TRUE_MESSAGE(passUntil(1000, [&] { return r.link.state() == FcState::Supported; }),
                             "the INAV link did not identify");
}

// The AUX channels at these positions until `n` samples have carried them; a
// sample asked for before the move does not count.
void hold(Host &h, uint16_t aux1, uint16_t aux2, uint16_t aux3, uint8_t n)
{
    const uint16_t rc[] = {1500, 1500, 1000, 1500, aux1, aux2, aux3, 1500};
    h.fc.setRc(rc, 8);
    uint8_t taken = 0;
    for (uint16_t i = 0; i < 500 && taken < n; i++)
    {
        pass();
        ControlSample s;
        if (fcStagePassSample(s) && s.values[4] == aux1 && s.values[5] == aux2 && s.values[6] == aux3)
        {
            taken++;
        }
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(n, taken, "the FC did not give the samples");
}

// A valid sample on the receiver's own input, AUX1 where given and the other
// AUX channels low. Its epoch is the input's and never changes here.
ControlSample at(uint16_t aux1)
{
    ControlSample s;
    for (uint8_t i = 0; i < 4; i++)
    {
        s.values[i] = 1500;
    }
    s.values[4] = aux1;
    s.values[5] = kLow;
    s.values[6] = kLow;
    s.count = 8;
    s.valid = true;
    return s;
}

// One pass per sample, each taken by the pass it was offered to.
void give(OwnSourcesLink &r, uint16_t aux1, uint8_t n)
{
    for (uint8_t i = 0; i < n; i++)
    {
        r.input.next = at(aux1);
        r.input.pending = true;
        pass();
        TEST_ASSERT_FALSE_MESSAGE(r.input.pending, "the link took no sample");
    }
}

void low(Host &h)
{
    hold(h, kLow, kLow, kLow, 3);
}

void low(OwnSourcesLink &r)
{
    give(r, kLow, 3);
}

// The case's document in place, then every AUX low long enough to re-arm each
// control and outlast its spacing, then the counts cleared: what an earlier
// case left latched is not this one's.
template <typename Link>
void settle(Link &link, const BridgeConfig &c = recordTrigger())
{
    cfg = c;
    low(link);
    passFor(kSpacingMs);
    camera.forget();
}

// Long enough for Setup's next document to be gathered.
void gather()
{
    passFor(kSnapshotPublishMs + kPassMs);
}

// Setup's cases share it: a bind spans two of them.
Host &setupHost()
{
    static Host h;
    return h;
}

// The Setup monitor's row for one action, as last gathered.
const ControlMonitor &row(ControlAction a)
{
    TEST_ASSERT_NOT_NULL(last);
    return last->controls[(uint8_t)a];
}

// A held camera's view, as composed, in both of the FC's message slots. The
// battery report keeps the media element from being empty.
bool viewOnTheWire(const Host &h)
{
    const OsdElements &e = fcStageElements();
    return cameraTruth().commandable() && e.media[0] != 0 && strcmp(h.fc.bfMessage(0), e.status) == 0 &&
           strcmp(h.fc.bfMessage(1), e.media) == 0;
}

bool slotsBlank(const Host &h)
{
    return strcmp(h.fc.bfMessage(0), " ") == 0 && strcmp(h.fc.bfMessage(1), " ") == 0;
}

} // namespace

// SetupApply's Factory Reset verb; no case reaches it.
bool setupFactoryErase()
{
    return true;
}

void setUp()
{
    // A case's own FC leaves the wire with it; Setup's stays, with what it has
    // queued.
    if (mspWire.fc == nullptr)
    {
        mspWire = MspWire();
    }
    if (view != OsdViewMode::Setup)
    {
        view = OsdViewMode::Run;
    }
}
void tearDown() {}

static void a_press_with_the_camera_function_off_reaches_no_camera()
{
    boot(false);
    Host h;
    standalone(h);
    settle(h);

    // A gated boot holds no camera, so this shows the press reaching nothing,
    // not which of the two stopped it.
    hold(h, kHigh, kLow, kLow, 2);
    TEST_ASSERT_TRUE(cameraFunctionGated());
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
    TEST_ASSERT_EQUAL((int)CameraLinkState::Idle, (int)camera.state);
}

static void a_press_in_run_with_the_camera_held_records()
{
    Host h;
    standalone(h);
    // The first pass opens the detection window; the camera is heard inside it
    // and held from here to the end of the history.
    boot(true);
    pass();
    TEST_ASSERT_TRUE(radio.hear(pairedBond(), now + kPassMs));
    TEST_ASSERT_TRUE_MESSAGE(passUntil(100, [] { return cameraTruth().commandable(); }), "the camera was not held");
    settle(h);

    hold(h, kHigh, kLow, kLow, 2);
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
    TEST_ASSERT_EQUAL((int)RecordDecision::Start, (int)camera.lastRecord);
}

static void a_press_outside_run_and_setup_reaches_no_camera()
{
    view = OsdViewMode::Boot;
    Host h;
    standalone(h);
    settle(h);

    hold(h, kHigh, kLow, kLow, 2);
    TEST_ASSERT_TRUE(cameraTruth().commandable());
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
}

static void a_latch_is_held_across_a_closed_gate()
{
    view = OsdViewMode::Boot;
    Host h;
    standalone(h);
    settle(h);
    hold(h, kHigh, kLow, kLow, 2);

    // The gate opens with the switch where it was: the press was spent.
    view = OsdViewMode::Run;
    hold(h, kHigh, kLow, kLow, 3);
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);

    // The next crossing is a press.
    hold(h, kLow, kLow, kLow, 2);
    passFor(kSpacingMs);
    hold(h, kHigh, kLow, kLow, 2);
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
}

static void a_record_switch_starts_on_entering_and_stops_on_leaving()
{
    Host h;
    standalone(h);
    BridgeConfig c = recordTrigger();
    c.record = controlKindDefaults(ControlKind::Switch, c.enabledModes, 1);
    settle(h, c);

    hold(h, kHigh, kLow, kLow, 2);
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
    TEST_ASSERT_EQUAL((int)RecordDecision::Start, (int)camera.lastRecord);

    // The camera still reports not recording: a Switch's leave is a stop
    // whatever it says.
    passFor(kSpacingMs);
    hold(h, kLow, kLow, kLow, 2);
    TEST_ASSERT_EQUAL_UINT32(2, camera.records);
    TEST_ASSERT_EQUAL((int)RecordDecision::Stop, (int)camera.lastRecord);
}

static void a_mode_trigger_asks_for_the_next_enabled_mode()
{
    Host h;
    standalone(h);
    BridgeConfig c = recordTrigger();
    c.mode = controlKindDefaults(ControlKind::Trigger, c.enabledModes, 2);
    settle(h, c);

    // The camera is in Video, so the next enabled mode is Photo.
    hold(h, kLow, kHigh, kLow, 2);
    TEST_ASSERT_EQUAL_UINT32(1, camera.modes);
    TEST_ASSERT_EQUAL((int)CameraMode::Photo, (int)camera.lastMode);
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
}

static void a_mode_selector_asks_for_its_regions_mode()
{
    Host h;
    standalone(h);
    BridgeConfig c = recordTrigger();
    c.mode = controlKindDefaults(ControlKind::Selector, c.enabledModes, 2);
    settle(h, c);

    hold(h, kLow, kHigh, kLow, 2);
    TEST_ASSERT_EQUAL_UINT32(1, camera.modes);
    TEST_ASSERT_EQUAL((int)CameraMode::Photo, (int)camera.lastMode);

    // The camera reports Video throughout: the region alone names the mode.
    passFor(kSpacingMs);
    hold(h, kLow, kLow, kLow, 2);
    TEST_ASSERT_EQUAL_UINT32(2, camera.modes);
    TEST_ASSERT_EQUAL((int)CameraMode::Video, (int)camera.lastMode);
}

static void switch_camera_rebaselines_every_control()
{
    Host h;
    standalone(h);
    BridgeConfig c = recordTrigger();
    c.switchCamera = controlKindDefaults(ControlKind::Trigger, c.enabledModes, 3);
    settle(h, c);

    // Record's first sample in range is the one Switch Camera presses on, so
    // without the re-baseline its second would be a press.
    hold(h, kLow, kLow, kHigh, 1);
    hold(h, kHigh, kLow, kHigh, 1);
    hold(h, kHigh, kLow, kHigh, 3);
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
    // With no other camera detected the switch kept the link.
    TEST_ASSERT_EQUAL((int)CameraLinkState::Connected, (int)cameraActiveLink());

    hold(h, kLow, kLow, kHigh, 2);
    passFor(kSpacingMs);
    hold(h, kHigh, kLow, kHigh, 2);
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
}

static void a_changed_control_rebaselines_and_an_unchanged_one_does_not()
{
    Host h;
    standalone(h);
    BridgeConfig c = recordTrigger();
    c.mode = controlKindDefaults(ControlKind::Trigger, c.enabledModes, 2);
    settle(h, c);

    // Both controls one sample into their range, then Record's range moves.
    hold(h, kHigh, kHigh, kLow, 1);
    cfg.record.range.min = 1400;
    hold(h, kHigh, kHigh, kLow, 3);
    // Record baselined inside its new range; Mode's second sample pressed.
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
    TEST_ASSERT_EQUAL_UINT32(1, camera.modes);
}

static void a_press_with_the_fc_not_qualified_reaches_no_camera()
{
    OwnSourcesLink r(kMspDeadlineMs);
    receiver(r, false);
    settle(r);

    // The samples are valid and the press is made; only the route refuses it.
    give(r, kHigh, 2);
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);

    // The same press with the input qualified.
    r.input.isQualified = true;
    give(r, kLow, 2);
    passFor(kSpacingMs);
    give(r, kHigh, 2);
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
}

static void a_pass_without_a_sample_sends_nothing()
{
    OwnSourcesLink r(kMspDeadlineMs);
    receiver(r, true);
    settle(r);

    // A press takes two samples in range: passes between them have none to
    // count.
    give(r, kHigh, 1);
    passFor(1000);
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
    give(r, kHigh, 1);
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
}

static void a_press_from_a_link_with_its_own_sources_records()
{
    OwnSourcesLink r(kMspDeadlineMs);
    receiver(r, true);
    settle(r);

    give(r, kHigh, 2);
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
    TEST_ASSERT_EQUAL((int)RecordDecision::Start, (int)camera.lastRecord);
    // The sample was the input's: nothing polled the FC for one.
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RC));
}

static void a_switch_moved_while_the_fc_was_away_is_not_a_press_when_it_returns()
{
    OwnSourcesLink r(kMspDeadlineMs);
    receiver(r, true);
    settle(r);

    // The receiver hears the FC go quiet; the pass after takes no sample.
    r.link.fcAbsent();
    pass();
    ControlSample none;
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());
    TEST_ASSERT_FALSE(fcStagePassSample(none));

    // Moved with the input's own epoch unchanged; taken once the FC is back.
    r.input.next = at(kHigh);
    r.input.pending = true;
    TEST_ASSERT_TRUE_MESSAGE(passUntil(1000, [&] { return !r.input.pending; }), "the FC did not come back");
    give(r, kHigh, 3);
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);

    // The next crossing after the return is a press.
    give(r, kLow, 2);
    passFor(kSpacingMs);
    give(r, kHigh, 2);
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
}

static void a_press_in_setup_with_the_camera_held_is_noted_and_marked_sent()
{
    view = OsdViewMode::Setup;
    Host &h = setupHost();
    standalone(h);
    settle(h);

    hold(h, kHigh, kLow, kLow, 2);
    gather();
    TEST_ASSERT_TRUE(setupControlsLive());
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
    TEST_ASSERT_TRUE(row(ControlAction::Record).haveEvent());
    TEST_ASSERT_TRUE(row(ControlAction::Record).eventAgeMs < 1000);
    TEST_ASSERT_TRUE(row(ControlAction::Record).pressSent);
}

static void the_set_the_monitor_reads_is_the_one_routed()
{
    Host &h = setupHost();
    settle(h);

    hold(h, kHigh, kLow, kLow, 2);
    gather();
    TEST_ASSERT_EQUAL_UINT32(1, camera.records);
    TEST_ASSERT_TRUE(row(ControlAction::Record).live);
    TEST_ASSERT_TRUE(row(ControlAction::Record).reading.baselined);
    TEST_ASSERT_TRUE(row(ControlAction::Record).reading.active);
    TEST_ASSERT_FALSE(row(ControlAction::Mode).live);

    hold(h, kLow, kLow, kLow, 2);
    gather();
    TEST_ASSERT_FALSE(row(ControlAction::Record).reading.active);
}

static void a_bind_that_released_the_active_camera_blanks_the_osd()
{
    Host &h = setupHost();
    TEST_ASSERT_TRUE_MESSAGE(passUntil(500, [&] { return viewOnTheWire(h); }), "the view was not on the wire");

    TEST_ASSERT_EQUAL((int)SetupRefusal::None, (int)cameraStartDiscovery(now));
    TEST_ASSERT_TRUE(radio.hear(secondBond(), now + kPassMs));
    pass();
    TEST_ASSERT_EQUAL((int)SetupRefusal::None, (int)cameraPair(secondBond(), now));
    TEST_ASSERT_EQUAL_UINT8(1, cameraPairing().releasedSlot());

    // The candidate never answers, so the bind keeps the camera released well
    // past this wait.
    TEST_ASSERT_TRUE_MESSAGE(passUntil(500, [&] { return slotsBlank(h); }), "the slots were not blanked");
    TEST_ASSERT_EQUAL_UINT8(1, cameraPairing().releasedSlot());
}

static void the_binds_end_puts_the_view_back()
{
    Host &h = setupHost();
    // The bind's bound, then the released camera dialled back.
    TEST_ASSERT_TRUE_MESSAGE(passUntil(2000, [] { return !cameraPairing().busy(); }), "the bind did not end");
    TEST_ASSERT_EQUAL((int)PairingOutcome::BindTimeout, (int)cameraPairing().outcome());

    TEST_ASSERT_TRUE_MESSAGE(passUntil(500, [&] { return viewOnTheWire(h); }), "the view did not come back");
    TEST_ASSERT_EQUAL((int)CameraLinkState::Connected, (int)cameraActiveLink());
}

static void a_press_in_setup_with_no_camera_is_noted_and_not_sent()
{
    Host &h = setupHost();
    // Removing the active camera drops its link; nothing is left to select.
    TEST_ASSERT_TRUE(cameraRemove(1).ok());
    pass();
    TEST_ASSERT_NULL(cameraActiveRecord());
    TEST_ASSERT_FALSE(setupControlsLive());
    settle(h);

    hold(h, kHigh, kLow, kLow, 2);
    gather();
    TEST_ASSERT_EQUAL_UINT32(0, camera.records);
    TEST_ASSERT_TRUE(row(ControlAction::Record).haveEvent());
    TEST_ASSERT_TRUE(row(ControlAction::Record).eventAgeMs < 1000);
    TEST_ASSERT_FALSE(row(ControlAction::Record).pressSent);
}

int main()
{
    // The registry is filled once, before the stack starts.
    radio.driver = &camera;
    cameraStackRadioBegin(0, 0);
    UNITY_BEGIN();
    RUN_TEST(a_press_with_the_camera_function_off_reaches_no_camera);
    RUN_TEST(a_press_in_run_with_the_camera_held_records);
    RUN_TEST(a_press_outside_run_and_setup_reaches_no_camera);
    RUN_TEST(a_latch_is_held_across_a_closed_gate);
    RUN_TEST(a_record_switch_starts_on_entering_and_stops_on_leaving);
    RUN_TEST(a_mode_trigger_asks_for_the_next_enabled_mode);
    RUN_TEST(a_mode_selector_asks_for_its_regions_mode);
    RUN_TEST(switch_camera_rebaselines_every_control);
    RUN_TEST(a_changed_control_rebaselines_and_an_unchanged_one_does_not);
    RUN_TEST(a_press_with_the_fc_not_qualified_reaches_no_camera);
    RUN_TEST(a_pass_without_a_sample_sends_nothing);
    RUN_TEST(a_press_from_a_link_with_its_own_sources_records);
    RUN_TEST(a_switch_moved_while_the_fc_was_away_is_not_a_press_when_it_returns);
    RUN_TEST(a_press_in_setup_with_the_camera_held_is_noted_and_marked_sent);
    RUN_TEST(the_set_the_monitor_reads_is_the_one_routed);
    RUN_TEST(a_bind_that_released_the_active_camera_blanks_the_osd);
    RUN_TEST(the_binds_end_puts_the_view_back);
    RUN_TEST(a_press_in_setup_with_no_camera_is_noted_and_not_sent);
    return UNITY_END();
}
