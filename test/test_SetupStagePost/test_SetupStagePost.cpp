// SetupStage's two posts from the server's task: a request, which the next
// pass applies, and the Identify lease, whose newest stamp the next pass
// applies once. The cases run in main()'s order as one bridge's history.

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

SetupRequest requestOf(SetupRequest::Kind kind)
{
    SetupRequest r;
    r.kind = kind;
    return r;
}

void publish()
{
    if (!setupStageDue(now))
    {
        return;
    }
    SnapshotSources src;
    src.mode = BridgeMode::Setup;
    src.target = "native";
    const SetupSnapshot *doc = setupStagePublish(now, src, conditions);
    if (doc != nullptr)
    {
        last = doc;
    }
}

void pass(uint32_t ms = kPassMs)
{
    now += ms;
    setupStageUpdate(now, nullptr);
    publish();
}

bool identifying()
{
    return last->identifyState != ChannelIdentify::State::Idle;
}

// Posted, then taken and answered by the next pass.
SetupReply apply(SetupRequest::Kind kind)
{
    TEST_ASSERT_TRUE(setupStageReceive(requestOf(kind)));
    pass();
    SetupReply reply;
    TEST_ASSERT_TRUE(setupTakeReply(reply));
    return reply;
}

void startIdentify()
{
    TEST_ASSERT_TRUE(apply(SetupRequest::Kind::IdentifyStart).ok());
    TEST_ASSERT_TRUE(identifying());
}

void cancelIdentify()
{
    TEST_ASSERT_TRUE(apply(SetupRequest::Kind::IdentifyCancel).ok());
    TEST_ASSERT_FALSE(identifying());
}

void begin()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    PairSet none;
    TEST_ASSERT_TRUE(seedInService(none, ConfigDefaults::make(none)));
    runtime.begin();
    cameraStackRadioBegin(0, 0);
    cameraStackBegin(runtime);
    setupStageBegin(runtime);
    pass();
}

} // namespace

bool setupFactoryErase()
{
    return true;
}

// One stage for every case, begun under the first case's protection.
void setUp()
{
    static bool begun = false;
    if (!begun)
    {
        begun = true;
        begin();
    }
}
void tearDown() {}

static void a_second_request_is_refused_until_the_first_is_taken()
{
    TEST_ASSERT_TRUE(setupStageReceive(requestOf(SetupRequest::Kind::DiscoveryClose)));
    TEST_ASSERT_FALSE(setupStageReceive(requestOf(SetupRequest::Kind::IdentifyStart)));

    pass();
    SetupReply reply;
    TEST_ASSERT_TRUE(setupTakeReply(reply));
    TEST_ASSERT_TRUE(reply.ok());
    pass();
    TEST_ASSERT_FALSE(setupTakeReply(reply));
    TEST_ASSERT_FALSE(identifying()); // the refused IdentifyStart never ran

    TEST_ASSERT_TRUE(apply(SetupRequest::Kind::DiscoveryClose).ok());
}

static void a_request_is_published_by_the_pass_that_applies_it()
{
    pass();
    TEST_ASSERT_TRUE(setupStageReceive(requestOf(SetupRequest::Kind::DiscoveryClose)));
    now += kPassMs;
    setupStageUpdate(now, nullptr);
    TEST_ASSERT_TRUE(setupStageDue(now));
    publish();
    SetupReply reply;
    TEST_ASSERT_TRUE(setupTakeReply(reply));
}

static void identify_ends_a_lease_after_the_newest_stamp()
{
    // Stamped halfway through the lease IdentifyStart set, so it ends later.
    startIdentify();
    pass(ChannelIdentify::kLeaseMs / 2);
    const uint32_t stamp = now;
    setupNoteIdentifyLease(stamp);

    while (now + kSnapshotPublishMs <= stamp + ChannelIdentify::kLeaseMs)
    {
        pass(kSnapshotPublishMs);
    }
    TEST_ASSERT_TRUE(identifying());
    pass(kSnapshotPublishMs);
    TEST_ASSERT_FALSE(identifying());
}

static void refreshing_within_the_lease_keeps_identify_running()
{
    startIdentify();
    for (uint32_t waited = 0; waited < 2 * ChannelIdentify::kLeaseMs; waited += kSnapshotPublishMs)
    {
        setupNoteIdentifyLease(now);
        pass(kSnapshotPublishMs);
    }
    TEST_ASSERT_TRUE(identifying());
    cancelIdentify();
}

static void a_stale_stamp_is_not_applied_again_after_identify_starts()
{
    // A stamp a whole lease older than the start: applied again on any later
    // pass, it would end Identify at once.
    setupNoteIdentifyLease(now);
    now += 2 * ChannelIdentify::kLeaseMs;

    startIdentify();
    pass(kSnapshotPublishMs);
    TEST_ASSERT_TRUE(identifying());
    cancelIdentify();
}

static void a_stamp_ahead_of_the_pass_does_not_end_identify()
{
    // The server's clock read after the pass read its own.
    startIdentify();
    setupNoteIdentifyLease(now + 5 * kPassMs);
    pass();
    TEST_ASSERT_TRUE(identifying());
    cancelIdentify();
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_second_request_is_refused_until_the_first_is_taken);
    RUN_TEST(a_request_is_published_by_the_pass_that_applies_it);
    RUN_TEST(identify_ends_a_lease_after_the_newest_stamp);
    RUN_TEST(refreshing_within_the_lease_keeps_identify_running);
    RUN_TEST(a_stale_stamp_is_not_applied_again_after_identify_starts);
    RUN_TEST(a_stamp_ahead_of_the_pass_does_not_end_identify);
    return UNITY_END();
}
