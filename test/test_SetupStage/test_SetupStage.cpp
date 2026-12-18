#include <algorithm>
#include <string.h>
#include <string>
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
const SetupSnapshot *last = nullptr;
uint16_t gathers = 0;

SetupRequest requestOf(SetupRequest::Kind kind)
{
    SetupRequest r;
    r.kind = kind;
    return r;
}

const ControlEvent kPress(ControlEventKind::Press);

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

bool pass(uint32_t ms = kPassMs)
{
    now += ms;
    setupStageUpdate(now, nullptr);
    return publish();
}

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

uint32_t published()
{
    return setupDocument().seq;
}

std::string document(uint16_t window = 4096)
{
    const SetupDocument d = setupDocument();
    std::string json(d.length, '#');
    for (uint16_t from = 0; from < d.length; from += window)
    {
        const uint16_t want = (uint16_t)std::min<size_t>(window, d.length - from);
        TEST_ASSERT_EQUAL_UINT16(want, setupDocumentRead(d.generation, from, &json[from], want));
    }
    return json;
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
    TEST_ASSERT_NOT_EQUAL_UINT16(0, setupDocument().length);
    TEST_ASSERT_EQUAL_UINT32(1, published());
    TEST_ASSERT_EQUAL_CHAR('{', document().front());
    TEST_ASSERT_EQUAL_CHAR('}', document().back());
    TEST_ASSERT_EQUAL_UINT16(1, gathers);
    TEST_ASSERT_FALSE(setupStageFailed());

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
    const uint32_t before = published();

    TEST_ASSERT_TRUE(apply(requestOf(SetupRequest::Kind::DiscoveryClose)).ok());
    TEST_ASSERT_EQUAL_UINT32(before + 1, published());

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

    for (uint32_t waited = 0; waited < ChannelIdentify::kAcquisitionMs; waited += kSnapshotPublishMs)
    {
        setupNoteIdentifyLease(now);
        pass(kSnapshotPublishMs);
    }
    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Rejected, (int)last->identifyState);
    TEST_ASSERT_EQUAL((int)ChannelIdentify::Rejection::NoMovement, (int)last->identifyRejection);
}

static void the_document_reads_the_same_a_window_at_a_time()
{
    const std::string whole = document();
    TEST_ASSERT_TRUE(whole == document(100));

    char past = '#';
    TEST_ASSERT_EQUAL_UINT16(0, setupDocumentRead(setupDocument().generation, (uint16_t)whole.size(), &past, 1));
    TEST_ASSERT_EQUAL_CHAR('#', past);
}

static void two_readers_share_one_window()
{
    const std::string whole = document();
    const SetupDocument d = setupDocument();
    char window[100];
    std::string one;
    std::string two;
    while (one.size() < whole.size() || two.size() < whole.size())
    {
        one.append(window, setupDocumentRead(d.generation, (uint16_t)one.size(), window, sizeof window));
        two.append(window, setupDocumentRead(d.generation, (uint16_t)two.size(), window, 64));
    }
    TEST_ASSERT_TRUE(whole == one);
    TEST_ASSERT_TRUE(whole == two);
}

static void a_read_of_a_document_gathered_again_gets_nothing()
{
    pass(kSnapshotPublishMs);
    const SetupDocument was = setupDocument();
    char window[16];
    TEST_ASSERT_EQUAL_UINT16(sizeof window, setupDocumentRead(was.generation, 0, window, sizeof window));

    const uint16_t before = gathers;
    pass(kSnapshotPublishMs);
    TEST_ASSERT_EQUAL_UINT16(before + 1, gathers);
    const SetupDocument is = setupDocument();
    TEST_ASSERT_TRUE(was.generation != is.generation);
    memset(window, '#', sizeof window);
    TEST_ASSERT_EQUAL_UINT16(0, setupDocumentRead(was.generation, 0, window, sizeof window));
    TEST_ASSERT_EQUAL_CHAR('#', window[0]);
    TEST_ASSERT_EQUAL_UINT16(sizeof window, setupDocumentRead(is.generation, 0, window, sizeof window));
    TEST_ASSERT_EQUAL_CHAR('{', window[0]);
}

static void a_held_document_is_not_gathered()
{
    pass(kSnapshotPublishMs);
    const std::string held = document();
    const uint32_t seq = published();
    const uint16_t before = gathers;

    setupDocumentHold(true);
    ControlSample sample;
    sample.count = 4;
    sample.values[0] = 1234;
    sample.valid = true;
    for (uint8_t i = 0; i < 10; i++)
    {
        now += kSnapshotPublishMs;
        setupStageUpdate(now, &sample);
        TEST_ASSERT_FALSE(publish());
    }
    TEST_ASSERT_EQUAL_UINT16(before, gathers);
    TEST_ASSERT_EQUAL_UINT32(seq, published());
    TEST_ASSERT_TRUE(held == document(64));

    setupDocumentHold(false);
    TEST_ASSERT_TRUE(pass());
    TEST_ASSERT_EQUAL_UINT16(before + 1, gathers);
    TEST_ASSERT_EQUAL_UINT16(1234, last->sample.values[0]);
    TEST_ASSERT_TRUE(held != document());
}

static void a_request_applied_under_a_hold_is_published_when_the_hold_ends()
{
    pass(kSnapshotPublishMs);
    const uint32_t seq = published();

    setupDocumentHold(true);
    setupStageReceive(requestOf(SetupRequest::Kind::DiscoveryClose));
    now += kPassMs;
    setupStageUpdate(now, nullptr);
    SetupReply reply;
    TEST_ASSERT_TRUE(setupTakeReply(reply));
    TEST_ASSERT_TRUE(reply.ok());
    TEST_ASSERT_FALSE(publish());
    TEST_ASSERT_FALSE(pass());
    TEST_ASSERT_EQUAL_UINT32(seq, published());

    setupDocumentHold(false);
    TEST_ASSERT_TRUE(pass());
    TEST_ASSERT_EQUAL_UINT32(seq + 1, published());
    TEST_ASSERT_FALSE(pass());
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
    RUN_TEST(the_document_reads_the_same_a_window_at_a_time);
    RUN_TEST(two_readers_share_one_window);
    RUN_TEST(a_read_of_a_document_gathered_again_gets_nothing);
    RUN_TEST(a_held_document_is_not_gathered);
    RUN_TEST(a_request_applied_under_a_hold_is_published_when_the_hold_ends);
    return UNITY_END();
}
