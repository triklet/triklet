// applySetup(): a Setup request to its owner, with the session's rules. The
// composition's verbs are bound here to a record of what was asked, so each
// case reads what reached the camera stack and the stores.

#include <unity.h>

#include "MemoryBlobStore.h"
#include "ScriptedKeyStore.h"
#include "SetupApply.h"

namespace
{

struct Verbs
{
    SetupSubstate held = SetupSubstate::Idle;
    bool claimRefused = false; // an upload took the session between the guard and the claim
    SetupRefusal pairAnswer = SetupRefusal::None;
    bool eraseLands = true;
    CommitResult removeAnswer{CommitStatus::Ok, Verdict()};

    int discoveryStarts = 0;
    int discoveryCloses = 0;
    int pairs = 0;
    int removes = 0;
    int camerasSaved = 0;
    int erases = 0;
    BleBond pairedBond; // what the last bind was asked for
    uint8_t removedSlot = 0;
};

Verbs v;

SetupRequest requestOf(SetupRequest::Kind kind)
{
    SetupRequest r;
    r.kind = kind;
    return r;
}

} // namespace

bool setupTryEnter(SetupSubstate want)
{
    if (v.claimRefused || v.held != SetupSubstate::Idle)
    {
        return false;
    }
    v.held = want;
    return true;
}

void setupLeave(SetupSubstate held)
{
    if (v.held == held)
    {
        v.held = SetupSubstate::Idle;
    }
}

SetupSubstate setupSubstate()
{
    return v.held;
}

SetupRefusal setupStartDiscovery(uint32_t)
{
    v.discoveryStarts++;
    return SetupRefusal::None;
}

void setupCloseDiscovery()
{
    v.discoveryCloses++;
}

SetupRefusal setupPairCamera(const BleBond &bond, uint32_t)
{
    v.pairs++;
    v.pairedBond = bond;
    return v.pairAnswer;
}

CommitResult setupRemoveCamera(uint8_t slot)
{
    v.removes++;
    v.removedSlot = slot;
    return v.removeAnswer;
}

void setupCamerasSaved()
{
    v.camerasSaved++;
}

bool setupFactoryErase()
{
    v.erases++;
    return v.eraseLands;
}

void setUp()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    v = Verbs();
}
void tearDown() {}

// While an operation holds the session only closing the sheet is taken,
// and nothing else reaches the camera stack or the stores.
static void a_held_session_refuses_everything_but_closing_the_sheet()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;
    v.held = SetupSubstate::FirmwareUpdate;

    const SetupRequest::Kind refused[] = {
        SetupRequest::Kind::DiscoveryStart,
        SetupRequest::Kind::Pair,
        SetupRequest::Kind::RemoveCamera,
        SetupRequest::Kind::SaveCameras,
        SetupRequest::Kind::SaveControls,
        SetupRequest::Kind::SaveConfig,
        SetupRequest::Kind::IdentifyStart,
        SetupRequest::Kind::IdentifyCancel,
        SetupRequest::Kind::FactoryReset,
    };
    for (SetupRequest::Kind k : refused)
    {
        TEST_ASSERT_EQUAL((int)SetupRefusal::Busy, (int)applySetup(s, rt, requestOf(k), 0).refusal);
    }
    TEST_ASSERT_EQUAL_INT(0, v.discoveryStarts + v.pairs + v.removes + v.camerasSaved + v.erases);
    TEST_ASSERT_FALSE(s.identify.active());

    const SetupReply close = applySetup(s, rt, requestOf(SetupRequest::Kind::DiscoveryClose), 0);
    TEST_ASSERT_TRUE(close.ok());
    TEST_ASSERT_EQUAL_INT(1, v.discoveryCloses);
    TEST_ASSERT_EQUAL((int)SetupSubstate::FirmwareUpdate, (int)v.held);
}

// The bind claims the session before it starts and keeps it while it runs.
static void a_started_bind_keeps_the_session()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;

    SetupRequest r = requestOf(SetupRequest::Kind::Pair);
    r.bond.addr[0] = 0xA5;
    r.bond.type = 1;
    const SetupReply rep = applySetup(s, rt, r, 0);
    TEST_ASSERT_TRUE(rep.ok());
    TEST_ASSERT_EQUAL_INT(1, v.pairs);
    TEST_ASSERT_EQUAL_HEX8(0xA5, v.pairedBond.addr[0]);
    TEST_ASSERT_EQUAL_UINT8(1, v.pairedBond.type);
    TEST_ASSERT_EQUAL((int)SetupSubstate::Pairing, (int)v.held);
}

// A bind that did not start gives the session back at once, with its refusal.
static void a_bind_that_did_not_start_gives_the_session_back()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;
    v.pairAnswer = SetupRefusal::NotInList;

    const SetupReply rep = applySetup(s, rt, requestOf(SetupRequest::Kind::Pair), 0);
    TEST_ASSERT_EQUAL((int)SetupRefusal::NotInList, (int)rep.refusal);
    TEST_ASSERT_EQUAL((int)SetupSubstate::Idle, (int)v.held);
}

// An upload that took the session first leaves the bind unstarted.
static void a_bind_that_loses_the_claim_is_busy_and_never_starts()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;
    v.claimRefused = true;

    const SetupReply rep = applySetup(s, rt, requestOf(SetupRequest::Kind::Pair), 0);
    TEST_ASSERT_EQUAL((int)SetupRefusal::Busy, (int)rep.refusal);
    TEST_ASSERT_EQUAL_INT(0, v.pairs);
}

// Identify starts on the card that asked and is cancelled; the routing gate,
// not the session, keeps its movements from a camera (setupControlsLive). A
// controls save commits, re-baselined, and the controls follow it from the
// next pass.
static void identify_starts_and_cancels_and_a_controls_save_commits()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;

    SetupRequest identify = requestOf(SetupRequest::Kind::IdentifyStart);
    identify.action = ControlAction::Mode;
    TEST_ASSERT_TRUE(applySetup(s, rt, identify, 0).ok());
    TEST_ASSERT_EQUAL((int)ControlAction::Mode, (int)s.identifyAction);
    TEST_ASSERT_TRUE(s.identify.active());
    TEST_ASSERT_TRUE(applySetup(s, rt, requestOf(SetupRequest::Kind::IdentifyCancel), 0).ok());
    TEST_ASSERT_FALSE(s.identify.active());

    SetupRequest save = requestOf(SetupRequest::Kind::SaveControls);
    save.controls = ControlsFields::of(rt.document().bridge);
    save.controls.record.aux = 2;
    TEST_ASSERT_TRUE(applySetup(s, rt, save, 0).ok());
    TEST_ASSERT_EQUAL_UINT8(2, rt.document().bridge.record.aux);
}

// The Cameras tab's Save commits, then the set follows the stores.
static void a_cameras_save_that_commits_is_followed_by_the_set()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;

    TEST_ASSERT_TRUE(applySetup(s, rt, requestOf(SetupRequest::Kind::SaveCameras), 0).ok());
    TEST_ASSERT_EQUAL_INT(1, v.camerasSaved);
}

// A refused save leaves the set where it was: slot 1 is named, but nothing is
// paired there.
static void a_refused_cameras_save_is_not_followed_by_the_set()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;
    SetupRequest r = requestOf(SetupRequest::Kind::SaveCameras);
    r.cameras.slots[0].present = true;

    TEST_ASSERT_FALSE(applySetup(s, rt, r, 0).ok());
    TEST_ASSERT_EQUAL_INT(0, v.camerasSaved);
}

// Remove answers with the stores' outcome, refused field and all.
static void remove_answers_with_the_commits_outcome()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;
    Verdict refused;
    refused.ok = false;
    refused.reason = ConfigReason::AuxOutOfRange;
    refused.slot = 2;
    v.removeAnswer = CommitResult(CommitStatus::StorageError, refused);

    SetupRequest r = requestOf(SetupRequest::Kind::RemoveCamera);
    r.slot = 2;
    const SetupReply rep = applySetup(s, rt, r, 0);
    TEST_ASSERT_EQUAL_INT(1, v.removes);
    TEST_ASSERT_EQUAL_UINT8(2, v.removedSlot);
    TEST_ASSERT_EQUAL((int)CommitStatus::StorageError, (int)rep.status);
    TEST_ASSERT_FALSE(rep.verdict.ok);
    TEST_ASSERT_EQUAL((int)ConfigReason::AuxOutOfRange, (int)rep.verdict.reason);
    TEST_ASSERT_EQUAL_UINT8(2, rep.verdict.slot);
}

// Claimed first and kept after a complete erase, so nothing else is
// admitted before the restart.
static void a_complete_factory_reset_keeps_the_session()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;
    s.identify.start(0);

    TEST_ASSERT_TRUE(applySetup(s, rt, requestOf(SetupRequest::Kind::FactoryReset), 0).ok());
    TEST_ASSERT_EQUAL_INT(1, v.erases);
    TEST_ASSERT_EQUAL((int)SetupSubstate::FactoryReset, (int)v.held);
    TEST_ASSERT_FALSE(s.identify.active());
}

// An erase that did not complete gives the session back, so the user may
// confirm again.
static void an_incomplete_factory_reset_gives_the_session_back()
{
    ConfigRuntime rt;
    rt.begin();
    SetupSession s;
    v.eraseLands = false;

    const SetupReply rep = applySetup(s, rt, requestOf(SetupRequest::Kind::FactoryReset), 0);
    TEST_ASSERT_EQUAL((int)CommitStatus::StorageError, (int)rep.status);
    TEST_ASSERT_EQUAL((int)SetupSubstate::Idle, (int)v.held);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_held_session_refuses_everything_but_closing_the_sheet);
    RUN_TEST(a_started_bind_keeps_the_session);
    RUN_TEST(a_bind_that_did_not_start_gives_the_session_back);
    RUN_TEST(a_bind_that_loses_the_claim_is_busy_and_never_starts);
    RUN_TEST(identify_starts_and_cancels_and_a_controls_save_commits);
    RUN_TEST(a_cameras_save_that_commits_is_followed_by_the_set);
    RUN_TEST(a_refused_cameras_save_is_not_followed_by_the_set);
    RUN_TEST(remove_answers_with_the_commits_outcome);
    RUN_TEST(a_complete_factory_reset_keeps_the_session);
    RUN_TEST(an_incomplete_factory_reset_gives_the_session_back);
    return UNITY_END();
}
