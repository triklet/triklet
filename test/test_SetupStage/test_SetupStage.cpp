// SetupStage: the Setup session through its public functions, over the camera
// stack on the radio double and the memory stores, with this file as the host.
// The stage is one set of objects per binary and nothing leaves Setup, so the
// cases run in main()'s order as one bridge's history.

#include <unity.h>

#include "CameraStack.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "FakeCameraRadio.h"
#include "MemoryBlobStore.h"
#include "NoDetails.h"
#include "ScriptedKeyStore.h"
#include "SetupApply.h"
#include "SetupStage.h"
#include "SnapshotPublish.h"
#include "StoreSeed.h"

namespace
{

const uint32_t kPassMs = 10;
uint32_t now = 1000;

ConfigRuntime runtime;
Diagnostics conditions;
const SetupSnapshot *last = nullptr; // the newest document admitted
uint16_t gathers = 0;

SetupRequest requestOf(SetupRequest::Kind kind)
{
    SetupRequest r;
    r.kind = kind;
    return r;
}

const ControlEvent kPress(ControlEventKind::Press);

// The publish step as a host runs it: the host's facts only when one is due.
bool publish()
{
    if (!setupStageDue(now))
    {
        return false;
    }
    gathers++;
    SnapshotSources src;
    src.mode = BridgeMode::Setup;
    src.target = "native";
    const SetupSnapshot *doc = setupStagePublish(now, src, conditions);
    if (doc != nullptr)
    {
        last = doc;
    }
    return doc != nullptr;
}

// A Setup pass without a sample, then its publish step.
bool pass(uint32_t ms = kPassMs)
{
    now += ms;
    setupStageUpdate(now, nullptr);
    return publish();
}

// A request through the slot, applied by the next pass; its reply.
SetupReply apply(const SetupRequest &r)
{
    setupStageReceive(r);
    now += kPassMs;
    setupStageUpdate(now, nullptr);
    SetupReply reply;
    TEST_ASSERT_TRUE(setupTakeReply(reply));
    TEST_ASSERT_TRUE(publish());
    return reply;
}

const ControlMonitor &recordRow()
{
    return last->controls[(uint8_t)ControlAction::Record];
}

} // namespace

bool setupFactoryErase()
{
    return true;
}

void setUp() {}
void tearDown() {}

static void a_press_before_the_first_setup_pass_is_dropped()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    // One GoPro paired and bonded. No driver is registered, so it is never held.
    PairSet paired;
    PairRecord &r = paired.records[0];
    r.slot = 1;
    r.model = CameraModel::GoPro;
    r.bondLen = kCameraBondBytes;
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
    {
        r.bond[i] = (uint8_t)(0xB0 + i);
    }
    TEST_ASSERT_TRUE(seedInService(paired, ConfigDefaults::make(paired)));
    TEST_ASSERT_TRUE(keys.add(r.bond, r.bondLen));
    runtime.begin();
    cameraStackRadioBegin(0, 0);
    cameraStackBegin(runtime);
    setupStageBegin(runtime);

    setupNoteControlEvent(ControlAction::Record, kPress, now);
    TEST_ASSERT_FALSE(setupControlsLive());

    TEST_ASSERT_TRUE(pass());
    TEST_ASSERT_FALSE(recordRow().haveEvent());
}

static void the_first_pass_published_and_the_next_waits_for_the_rate()
{
    uint16_t len = 0;
    uint32_t seq = 0;
    TEST_ASSERT_NOT_EQUAL(0, setupPublishedJson(len, seq)[0]);
    TEST_ASSERT_NOT_EQUAL_UINT16(0, len);
    TEST_ASSERT_EQUAL_UINT32(1, seq);
    TEST_ASSERT_EQUAL_UINT16(1, gathers);
    TEST_ASSERT_FALSE(setupStageFailed());

    // Nothing is due again until the rate allows.
    TEST_ASSERT_FALSE(pass());
    TEST_ASSERT_EQUAL_UINT16(1, gathers);
    pass(kSnapshotPublishMs);
    TEST_ASSERT_EQUAL_UINT16(2, gathers);
}

static void the_document_carries_the_bonds_and_the_target()
{
    TEST_ASSERT_EQUAL_UINT8(1, last->bondCount);
    TEST_ASSERT_EQUAL_STRING("native", last->target);
    TEST_ASSERT_EQUAL((int)SetupSubstate::Idle, (int)last->substate);
}

static void a_request_is_applied_and_replied_once_and_published_at_once()
{
    uint16_t len = 0;
    uint32_t before = 0;
    (void)setupPublishedJson(len, before);

    TEST_ASSERT_TRUE(apply(requestOf(SetupRequest::Kind::DiscoveryClose)).ok());
    uint32_t after = 0;
    (void)setupPublishedJson(len, after);
    TEST_ASSERT_EQUAL_UINT32(before + 1, after);

    SetupReply again;
    TEST_ASSERT_FALSE(setupTakeReply(again));
    now += kPassMs;
    setupStageUpdate(now, nullptr);
    TEST_ASSERT_FALSE(setupTakeReply(again));
}

static void an_update_holding_the_session_refuses_all_but_closing_the_sheet()
{
    TEST_ASSERT_TRUE(setupTryEnter(SetupSubstate::FirmwareUpdate));

    TEST_ASSERT_EQUAL((int)SetupRefusal::Busy, (int)apply(requestOf(SetupRequest::Kind::DiscoveryStart)).refusal);
    TEST_ASSERT_TRUE(apply(requestOf(SetupRequest::Kind::DiscoveryClose)).ok());
    TEST_ASSERT_EQUAL((int)SetupSubstate::FirmwareUpdate, (int)last->substate);

    setupLeave(SetupSubstate::FirmwareUpdate);
    TEST_ASSERT_EQUAL((int)SetupSubstate::Idle, (int)setupSubstate());
}

static void a_bind_that_is_over_frees_the_holder()
{
    TEST_ASSERT_TRUE(setupTryEnter(SetupSubstate::Pairing));

    pass();
    TEST_ASSERT_EQUAL((int)SetupSubstate::Idle, (int)setupSubstate());
}

static void a_press_shows_until_the_next_and_a_new_one_is_unsent()
{
    setupNoteControlEvent(ControlAction::Record, kPress, now);
    setupNotePressSent(ControlAction::Record, kPress);
    pass(kSnapshotPublishMs);
    TEST_ASSERT_TRUE(recordRow().haveEvent());
    TEST_ASSERT_TRUE(recordRow().pressSent);

    setupNoteControlEvent(ControlAction::Record, kPress, now);
    pass(kSnapshotPublishMs);
    TEST_ASSERT_FALSE(recordRow().pressSent);
}

static void the_controls_are_not_live_without_an_active_camera()
{
    TEST_ASSERT_NULL(cameraActiveRecord());
    TEST_ASSERT_FALSE(setupControlsLive());
}

static void identify_gives_up_when_no_sample_arrives()
{
    TEST_ASSERT_TRUE(apply(requestOf(SetupRequest::Kind::IdentifyStart)).ok());
    TEST_ASSERT_TRUE(last->identifyState != ChannelIdentify::State::Idle);

    // The page keeps its lease; the samples never come.
    for (uint32_t waited = 0; waited < ChannelIdentify::kAcquisitionMs; waited += kSnapshotPublishMs)
    {
        setupNoteIdentifyLease(now);
        pass(kSnapshotPublishMs);
    }
    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Rejected, (int)last->identifyState);
    TEST_ASSERT_EQUAL((int)ChannelIdentify::Rejection::NoMovement, (int)last->identifyRejection);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_press_before_the_first_setup_pass_is_dropped);
    RUN_TEST(the_first_pass_published_and_the_next_waits_for_the_rate);
    RUN_TEST(the_document_carries_the_bonds_and_the_target);
    RUN_TEST(a_request_is_applied_and_replied_once_and_published_at_once);
    RUN_TEST(an_update_holding_the_session_refuses_all_but_closing_the_sheet);
    RUN_TEST(a_bind_that_is_over_frees_the_holder);
    RUN_TEST(a_press_shows_until_the_next_and_a_new_one_is_unsent);
    RUN_TEST(the_controls_are_not_live_without_an_active_camera);
    RUN_TEST(identify_gives_up_when_no_sample_arrives);
    return UNITY_END();
}
