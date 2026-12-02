// Pairing: a selected candidate bound, persisted and held -- into an empty set,
// and with a camera held, which is released for the bind and restored only if
// the bind does not pair -- run end to end over a scripted driver,
// MemoryBlobStore and a scripted key store. The bind's bound, every outcome
// shown and never restarting anything, the outcomes (PAIRED, BIND_FAILED,
// BIND_TIMEOUT and the rest), the SETUP_PAIRING radio bracket. The native
// halves of pairing inside the session, of the camera set's binds, and of a
// bind failing while the previously active camera waits to be reconnected; the
// bench halves stay OPEN with their owners.

#include <unity.h>

#include "ActiveCamera.h"
#include "CameraBond.h"
#include "CameraRequests.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "ConfigRuntime.h"
#include "MemoryBlobStore.h"
#include "RuntimePersist.h"
#include "Pairing.h"
#include "ScriptedKeyStore.h"

void setUp()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
}
void tearDown() {}

namespace
{

// How the scripted camera answers a directed connect: the transport pairs
// before it discovers (GoProTransport), so a Connected bind has also put a
// bond into the key store, as NimBLE would.
enum class Answer : uint8_t
{
    Connects,
    Refuses,
    Silent,
};

struct FakeDriver : public CameraDriver
{
    Answer answer;        // how a candidate answers a bind
    Answer restoreAnswer; // how a paired camera answers a reconnect
    CameraLinkState ls;
    CameraRecord last; // what connect() last named
    uint32_t connects;
    uint32_t disconnects;
    bool pending;
    CameraLinkEvent event;

    // The family this one serves; a GoPro unless a test says otherwise, which
    // is what the cross-model bind below varies.
    CameraModel family;

    // A bind the camera's owner must approve. `binding` is what bind() sets and
    // connect() clears, so a test can check that an approval is only ever
    // waited for during a bind.
    bool binding;
    bool waitingApprove;

    // The SETUP_PAIRING radio bracket as connect() found it, read off the scan
    // the rig hands over: a bind's connect must find the bracket already open.
    const CameraScan *scan;
    bool bracketedAtConnect;

    FakeDriver()
        : answer(Answer::Connects), restoreAnswer(Answer::Connects), ls(CameraLinkState::Idle),
          last(), connects(0),
          disconnects(0), pending(false), event(CameraLinkEvent::Failed),
          family(CameraModel::GoPro), binding(false), waitingApprove(false), scan(nullptr),
          bracketedAtConnect(false) {}

    CameraProtocol protocol() const override { return cameraModelFacts(family).protocol; }
    void connect(const CameraRecord &r, uint32_t, bool) override
    {
        last = r;
        connects++;
        binding = false;
        ls = CameraLinkState::Connecting;
        bracketedAtConnect = scan != nullptr && scan->policy() == BlePolicy::SetupPairing;
    }
    void disconnect() override
    {
        ls = CameraLinkState::Idle;
        disconnects++;
    }
    CameraLinkState linkState() const override { return ls; }
    // The held connection: the camera connect() last named, while it is held.
    bool holds(const CameraRecord &r) const override
    {
        BleBond held, asked;
        return ls == CameraLinkState::Connected && BleBond::unpack(last, held) && BleBond::unpack(r, asked) &&
               held == asked;
    }
    bool takeLinkEvent(CameraLinkEvent &out) override
    {
        if (!pending)
            return false;
        out = event;
        pending = false;
        return true;
    }
    // ONE definition of "the connect completed", shared with ownerApproves():
    // a driver raises Connected when the camera is actually usable, and for a
    // bind that needed an approval that is the moment the owner gave it -- not
    // the moment the transport came up.
    void connectSucceeded()
    {
        if (last.slot == 0)
            keys.add(last.bond, last.bondLen); // a bind stores the key
        ls = CameraLinkState::Connected;
        pending = true;
        event = CameraLinkEvent::Connected;
    }
    void update(uint32_t) override
    {
        if (waitingApprove)
            return;                                               // answered, and waiting on a person
        const Answer a = last.slot != 0 ? restoreAnswer : answer; // a candidate has no slot
        if (ls != CameraLinkState::Connecting || a == Answer::Silent)
            return;
        if (a == Answer::Connects)
        {
            connectSucceeded();
            return;
        }
        ls = CameraLinkState::Idle;
        pending = true;
        event = CameraLinkEvent::Failed;
    }
    void loseConnection()
    {
        ls = CameraLinkState::Idle;
        pending = true;
        event = CameraLinkEvent::Lost;
    }
    // The stack bonds with the candidate while the bind is still in flight,
    // which is before the driver says the camera is usable.
    void stackBonds() { keys.add(last.bond, last.bondLen); }

    void bind(const CameraRecord &r, uint32_t now) override
    {
        connect(r, now, false);
        binding = true;
    }
    bool awaitingApproval() const override { return waitingApprove; }

    // The camera answers "approval required": it has ANSWERED, so the link is
    // up and nothing is decided. Only a bind may wait for what follows.
    void asksItsOwner()
    {
        TEST_ASSERT_TRUE_MESSAGE(binding, "a reconnect must never wait for an approval");
        ls = CameraLinkState::Connected;
        waitingApprove = true;
    }

    // The owner approves: the driver sends its acknowledgement and the bind is
    // done, which reaches Pairing as the Connected it was waiting for.
    void ownerApproves()
    {
        waitingApprove = false;
        connectSucceeded();
    }

    bool takeTelemetry(CameraTelemetry &) override { return false; }
    bool sendRecord(RecordDecision, uint32_t) override { return false; }
    bool sendMode(CameraMode, uint32_t) override { return false; }
    bool commandPending() const override { return false; }
    bool takeCommandOutcome(CameraCommand &, CameraCommandOutcome &) override { return false; }
};

DiscoveryCandidate candidate(uint8_t addrByte, CameraModel m = CameraModel::GoPro)
{
    DiscoveryCandidate c;
    for (uint8_t i = 0; i < 6; i++)
        c.bond.addr[i] = (uint8_t)(addrByte + i);
    c.bond.type = 1;
    c.identity.model = m;
    return c;
}

struct Rig
{
    ConfigRuntime runtime;
    FakeDriver drv;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    ActiveCamera active;
    Pairing pairing;
    uint32_t now;

    // A bind runs in Setup, where the scan's policy shows the bracket.
    Rig()
        : scan(drivers), set(scan, 5000), active(set, drivers),
          pairing(set, drivers, active, scan), now(1000)
    {
        persistRuntime = &runtime;
        drivers.add(drv);
        drv.scan = &scan;
        scan.enterSetup();
        runtime.begin();
    }

    // The SETUP_PAIRING radio policy: the bind has the radio.
    bool bracketed() const { return scan.policy() == BlePolicy::SetupPairing; }

    void step(uint32_t ms)
    {
        now += ms;
        pairing.update(now);
    }

    // A bind of the candidate at 0x40, started and given one pass to answer.
    void bind(Answer a = Answer::Connects)
    {
        drv.answer = a;
        TEST_ASSERT_EQUAL(PairingStart::Started, pairing.start(candidate(0x40), now));
        step(10);
    }

    // The set the next boot would load.
    PairSet reloadedPairs()
    {
        ConfigRuntime next;
        next.begin();
        return next.pairs();
    }
};

// An image carrying BOTH drivers, for the binds that span two of them:
// the camera released and the camera bound are different
// models, so one driver drops and another connects. Availability is the
// scan's, because it is the radio's and not a family's.
struct TwoModelRig
{
    ConfigRuntime runtime;
    FakeDriver gopro;
    FakeDriver nano;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    ActiveCamera active;
    Pairing pairing;
    uint32_t now;

    TwoModelRig()
        : scan(drivers), set(scan, 5000), active(set, drivers),
          pairing(set, drivers, active, scan), now(1000)
    {
        persistRuntime = &runtime;
        nano.family = CameraModel::OsmoNano;
        drivers.add(gopro);
        drivers.add(nano);
        gopro.scan = &scan;
        nano.scan = &scan;
        scan.enterSetup();
        runtime.begin();
    }

    void step(uint32_t ms)
    {
        now += ms;
        pairing.update(now);
    }

    // Slot 1 is a paired GoPro, held and active -- the state a second bind
    // starts from (a bind while a connection is held).
    void holdGoPro()
    {
        uint8_t raw[kCameraBondBytes];
        BleBond b;
        for (uint8_t i = 0; i < 6; i++)
            b.addr[i] = (uint8_t)(0x10 + i);
        b.type = 1;
        const uint8_t n = b.pack(raw);
        const uint8_t slot = set.add(CameraModel::GoPro, raw, n, "Front GoPro", "FRNT");
        TEST_ASSERT_EQUAL_UINT8(1, slot);
        active.adopt(slot);
        active.update(now); // the directed connect
        now += 1;
        active.update(now); // the driver answers it
        TEST_ASSERT_TRUE(active.connected());
    }
};

} // namespace

// ---- First camera: bound, persisted, held -----------------------------------

// The whole first-camera path: the bracket opens before the connect, the bind
// completes, the record commits at slot 1 and the entry at priority 1 as Camera 1
// and CAM1, the set follows, and the camera stays connected as the active one.
static void a_selected_candidate_is_bound_paired_and_held()
{
    Rig r;
    const DiscoveryCandidate c = candidate(0x40);

    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(c, r.now));
    TEST_ASSERT_TRUE(r.pairing.busy());
    TEST_ASSERT_TRUE(r.bracketed());
    TEST_ASSERT_TRUE(r.drv.bracketedAtConnect);
    TEST_ASSERT_EQUAL(1, r.drv.connects);
    BleBond named;
    TEST_ASSERT_TRUE(BleBond::unpack(r.drv.last, named));
    TEST_ASSERT_TRUE(named == c.bond);

    r.step(10);
    TEST_ASSERT_FALSE(r.pairing.busy());
    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
    TEST_ASSERT_EQUAL(1, r.pairing.pairedSlot());
    TEST_ASSERT_FALSE(r.bracketed());

    const CameraRecord *held = r.set.bySlot(1);
    TEST_ASSERT_NOT_NULL(held);
    TEST_ASSERT_EQUAL_STRING("Camera 1", held->cameraName);
    TEST_ASSERT_EQUAL_STRING("CAM1", held->osdName);
    TEST_ASSERT_EQUAL(1, r.active.activeSlot());
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, r.drv.linkState());
    TEST_ASSERT_EQUAL(0, r.drv.disconnects);

    const CameraConfig &entry = r.runtime.document().cameras[0];
    TEST_ASSERT_EQUAL(1, entry.priorityRank);
    TEST_ASSERT_EQUAL_STRING("CAM1", entry.osdName);
    const PairSet next = r.reloadedPairs();
    TEST_ASSERT_EQUAL(1, next.records[0].slot);
    TEST_ASSERT_EQUAL_MEMORY(held->bond, next.records[0].bond, kCameraBondBytes);
}

// Once paired, the camera is owned -- a loss reconnects the same one.
static void the_paired_camera_is_reconnected_after_a_loss()
{
    Rig r;
    r.bind();
    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());

    r.drv.loseConnection();
    r.now += 10;
    r.active.update(r.now); // takes the loss, backs off
    r.now += 1000;
    r.active.update(r.now); // the attempt, on the same record
    TEST_ASSERT_EQUAL(2, r.drv.connects);
    TEST_ASSERT_EQUAL(1, r.drv.last.slot);
    TEST_ASSERT_EQUAL(1, r.active.activeSlot());
}

// ---- The bind's failures: shown, nothing paired, nothing restarted ----------

static void a_refused_bind_is_bind_failed_and_pairs_nothing()
{
    Rig r;
    r.bind(Answer::Refuses);

    TEST_ASSERT_EQUAL(PairingOutcome::BindFailed, r.pairing.outcome());
    TEST_ASSERT_FALSE(r.pairing.busy());
    TEST_ASSERT_FALSE(r.bracketed());
    TEST_ASSERT_EQUAL(0, r.set.count());
    TEST_ASSERT_EQUAL(0, r.active.activeSlot());
    TEST_ASSERT_FALSE(r.reloadedPairs().records[0].used());
}

// 15 s is a maximum, and a bind with no answer ends there.
static void a_bind_with_no_answer_times_out_at_its_bound()
{
    Rig r;
    r.drv.answer = Answer::Silent;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));

    r.step(Pairing::kBindBoundMs - 1);
    TEST_ASSERT_TRUE(r.pairing.busy());
    TEST_ASSERT_TRUE(r.bracketed());

    r.step(1);
    TEST_ASSERT_EQUAL(PairingOutcome::BindTimeout, r.pairing.outcome());
    TEST_ASSERT_EQUAL(1, r.drv.disconnects);
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, r.drv.linkState());
    TEST_ASSERT_FALSE(r.bracketed());
    TEST_ASSERT_EQUAL(0, r.set.count());
}

// An answer that arrives on the bound is an answer: the bind has it.
static void an_answer_on_the_bound_is_not_a_timeout()
{
    Rig r;
    r.drv.answer = Answer::Silent;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));
    r.step(Pairing::kBindBoundMs - 1);
    r.drv.answer = Answer::Connects;
    r.step(1);
    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
}

// Not paired until the record commits. The link goes, the bond the stack made
// goes, and the set is untouched.
static void a_record_that_does_not_commit_is_bind_failed_and_the_bond_goes()
{
    Rig r;
    blobs.failNextWrite(kPairKeyA);
    r.bind();

    TEST_ASSERT_EQUAL(PairingOutcome::BindFailed, r.pairing.outcome());
    TEST_ASSERT_EQUAL(1, r.drv.disconnects);
    uint8_t raw[kCameraBondBytes];
    candidate(0x40).bond.pack(raw);
    TEST_ASSERT_FALSE(keys.holds(raw, kCameraBondBytes));
    TEST_ASSERT_EQUAL(0, r.set.count());
    TEST_ASSERT_EQUAL(0, r.active.activeSlot());
    TEST_ASSERT_FALSE(r.reloadedPairs().records[0].used());
}

// A bind that bonded and then did not pair leaves no bond, whatever ended it:
// here the camera's refusal, and below the bound.
static void a_bind_that_bonds_and_is_then_refused_leaves_no_bond()
{
    Rig r;
    r.drv.answer = Answer::Silent;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));
    r.drv.stackBonds();
    TEST_ASSERT_EQUAL_UINT8(1, keys.bondCount());

    r.drv.answer = Answer::Refuses;
    r.step(10);
    TEST_ASSERT_EQUAL(PairingOutcome::BindFailed, r.pairing.outcome());
    TEST_ASSERT_EQUAL_UINT8(0, keys.bondCount());
}

static void a_bind_that_bonds_and_then_times_out_leaves_no_bond()
{
    Rig r;
    r.drv.answer = Answer::Silent;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));
    r.drv.stackBonds();

    r.step(Pairing::kBindBoundMs);
    TEST_ASSERT_EQUAL(PairingOutcome::BindTimeout, r.pairing.outcome());
    TEST_ASSERT_EQUAL_UINT8(0, keys.bondCount());
}

// And it is that bind's bond alone: a paired camera's stays.
static void a_failed_bind_leaves_a_paired_cameras_bond()
{
    Rig r;
    r.bind();
    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
    const CameraRecord *paired = r.set.bySlot(1);
    TEST_ASSERT_NOT_NULL(paired);

    r.drv.answer = Answer::Silent;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x50), r.now));
    r.drv.stackBonds();
    TEST_ASSERT_EQUAL_UINT8(2, keys.bondCount());
    r.drv.answer = Answer::Refuses;
    r.step(10);

    TEST_ASSERT_EQUAL_UINT8(1, keys.bondCount());
    TEST_ASSERT_TRUE(keys.holds(paired->bond, paired->bondLen));
}

// The entry failing after the record landed is still PAIRED, and held.
// What the stores then read (Degraded until a commit lands it) is
// test_configruntime's.
static void an_entry_that_does_not_commit_is_still_paired()
{
    Rig r;
    blobs.failNextWrite(kConfigKeyA);
    r.bind();

    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
    TEST_ASSERT_EQUAL(1, r.active.activeSlot());
    TEST_ASSERT_EQUAL_STRING("CAM1", r.set.bySlot(1)->osdName);
}

// ---- what does not start ------------------------------------------------------

// SET_FULL is refused before anything is disconnected or bracketed.
static void a_full_set_is_set_full_and_nothing_starts()
{
    Rig r;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        uint8_t raw[kCameraBondBytes];
        candidate((uint8_t)(0x10 * (i + 1))).bond.pack(raw);
        TEST_ASSERT_NOT_EQUAL(0, r.set.add(CameraModel::GoPro, raw, kCameraBondBytes, "x", "X"));
    }
    TEST_ASSERT_EQUAL(PairingStart::SetFull, r.pairing.start(candidate(0x40), r.now));
    TEST_ASSERT_EQUAL(PairingOutcome::SetFull, r.pairing.outcome());
    TEST_ASSERT_EQUAL(0, r.drv.connects);
    TEST_ASSERT_FALSE(r.bracketed());
}

// ---- A bind with a camera held ----------------------------------------------

// A bind with camera A held: A is released for the bind, B is bound, added at
// the lowest free slot and lowest priority as CAMn, and kept connected as the
// active camera; A is not reconnected. The sheet can name the
// released camera while the bind runs, and the bracket closes with the bind.
static void a_held_camera_is_released_and_the_paired_camera_replaces_it()
{
    Rig r;
    r.bind(); // camera A, slot 1, held
    const uint32_t d0 = r.drv.disconnects;
    const uint32_t connects = r.drv.connects;

    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x60), r.now));
    TEST_ASSERT_EQUAL_MESSAGE(d0 + 1, r.drv.disconnects, "A was not released before the bind");
    TEST_ASSERT_EQUAL(1, r.pairing.releasedSlot());
    TEST_ASSERT_EQUAL(0, r.drv.last.slot); // the connect names the candidate
    TEST_ASSERT_TRUE(r.bracketed());

    r.step(10); // bound and persisted
    TEST_ASSERT_FALSE(r.pairing.busy());
    TEST_ASSERT_FALSE_MESSAGE(r.bracketed(), "the bracket outlived the bind");
    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
    TEST_ASSERT_EQUAL(2, r.pairing.pairedSlot());
    TEST_ASSERT_EQUAL(2, r.active.activeSlot());
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, r.drv.linkState());
    TEST_ASSERT_EQUAL_MESSAGE(d0 + 1, r.drv.disconnects, "the paired camera was disconnected");
    TEST_ASSERT_EQUAL_MESSAGE(connects + 1, r.drv.connects, "the released camera was reconnected");
    TEST_ASSERT_EQUAL(2, r.set.count());
    TEST_ASSERT_EQUAL_STRING("CAM2", r.set.bySlot(2)->osdName);
    TEST_ASSERT_EQUAL(2, r.set.byPriority(1)->slot);
    TEST_ASSERT_EQUAL_MESSAGE(2, r.runtime.document().cameras[1].priorityRank, "becoming active moved its priority");
}

// A bind that fails, and one that times out, with camera A waiting:
// the outcome is reported, A is reconnected and the set is unchanged.
static void a_failed_or_timed_out_bind_reconnects_the_released_camera()
{
    {
        Rig r;
        r.bind();
        r.drv.answer = Answer::Refuses;
        TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x60), r.now));
        r.step(10); // refused; A reconnecting
        TEST_ASSERT_TRUE(r.pairing.busy());
        TEST_ASSERT_EQUAL(1, r.drv.last.slot);
        r.step(10);
        TEST_ASSERT_FALSE(r.pairing.busy());
        TEST_ASSERT_EQUAL(PairingOutcome::BindFailed, r.pairing.outcome());
        TEST_ASSERT_EQUAL(1, r.set.count());
        TEST_ASSERT_EQUAL(1, r.active.activeSlot());
        TEST_ASSERT_EQUAL(CameraLinkState::Connected, r.drv.linkState());
    }
    blobs = MemoryBlobStore(); // a second bridge, not the first one's store
    keys = ScriptedKeyStore();
    {
        Rig r;
        r.bind();
        r.drv.answer = Answer::Silent;
        TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x60), r.now));
        r.step(Pairing::kBindBoundMs);
        TEST_ASSERT_TRUE(r.pairing.busy());
        TEST_ASSERT_EQUAL(1, r.drv.last.slot);
        r.step(10);
        TEST_ASSERT_EQUAL(PairingOutcome::BindTimeout, r.pairing.outcome());
        TEST_ASSERT_EQUAL(1, r.set.count());
        TEST_ASSERT_EQUAL(1, r.active.activeSlot());
        TEST_ASSERT_EQUAL(CameraLinkState::Connected, r.drv.linkState());
    }
}

// A released camera that does not answer after a failed bind is still the
// active one: the outcome is the bind's, and ActiveCamera keeps reconnecting it.
static void a_released_camera_that_does_not_answer_stays_the_active_one()
{
    Rig r;
    r.bind();
    r.drv.answer = Answer::Refuses;
    r.drv.restoreAnswer = Answer::Silent;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x60), r.now));
    r.step(10);
    TEST_ASSERT_TRUE(r.pairing.busy());
    r.step(Pairing::kRestoreBoundMs);
    TEST_ASSERT_FALSE(r.pairing.busy());
    TEST_ASSERT_EQUAL(PairingOutcome::BindFailed, r.pairing.outcome());
    TEST_ASSERT_EQUAL(1, r.active.activeSlot());

    r.drv.restoreAnswer = Answer::Connects;
    r.now += 10;
    r.active.update(r.now);
    r.now += 10;
    r.active.update(r.now);
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, r.drv.linkState());
    TEST_ASSERT_EQUAL(1, r.drv.last.slot);
}

static void a_second_start_while_binding_is_refused()
{
    Rig r;
    r.drv.answer = Answer::Silent;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));
    TEST_ASSERT_EQUAL(PairingStart::Busy, r.pairing.start(candidate(0x60), r.now));
    TEST_ASSERT_EQUAL(1, r.drv.connects);
    TEST_ASSERT_TRUE(r.bracketed());
}

static void a_candidate_no_driver_in_the_image_serves_is_refused()
{
    Rig r;
    TEST_ASSERT_EQUAL(PairingStart::NotServed, r.pairing.start(candidate(0x40, CameraModel::OsmoNano), r.now));
    TEST_ASSERT_EQUAL(0, r.drv.connects);
    TEST_ASSERT_FALSE_MESSAGE(r.bracketed(), "the bracket was left open for a bind that never began");
}

// ---- the key store's room, asked before anything is released -----------------

namespace
{

// Seven cameras paired one after another, the last of them held, and one bond
// no record names: what a failed bind leaves until the next load. The key store
// is full with a slot free.
void pairSevenAndLeaveAnOrphan(Rig &r)
{
    for (uint8_t i = 0; i < kCameraSlots - 1; i++)
    {
        TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate((uint8_t)(0x10 * (i + 1))), r.now));
        r.step(10);
        TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
    }
    uint8_t orphan[kCameraBondBytes];
    candidate(0xA0).bond.pack(orphan);
    TEST_ASSERT_TRUE(keys.add(orphan, kCameraBondBytes));
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, keys.bondCount());
}

} // namespace

// The orphan is cleared and the eighth camera pairs: eight cameras, eight bonds.
static void a_full_key_store_with_a_slot_free_is_cleared_and_the_bind_runs()
{
    Rig r;
    pairSevenAndLeaveAnOrphan(r);

    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x90), r.now));
    r.step(10);
    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, r.set.count());
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, keys.bondCount());
    uint8_t orphan[kCameraBondBytes];
    candidate(0xA0).bond.pack(orphan);
    TEST_ASSERT_FALSE_MESSAGE(keys.holds(orphan, kCameraBondBytes), "the orphan kept a camera's place");
}

// A key store that stays full refuses the bind where SET_FULL would: before the
// held camera is released, the radio bracketed or the candidate connected.
static void a_key_store_that_stays_full_refuses_before_anything_is_released()
{
    Rig r;
    pairSevenAndLeaveAnOrphan(r);
    const uint32_t disconnects = r.drv.disconnects;
    const uint32_t connects = r.drv.connects;

    keys.failNextRemove();
    TEST_ASSERT_EQUAL(PairingStart::KeyStoreFull, r.pairing.start(candidate(0x90), r.now));
    TEST_ASSERT_FALSE(r.pairing.busy());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(disconnects, r.drv.disconnects, "the held camera was released");
    TEST_ASSERT_EQUAL_UINT32(connects, r.drv.connects);
    TEST_ASSERT_FALSE(r.bracketed());
    TEST_ASSERT_EQUAL_UINT8(7, r.active.activeSlot());
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, r.drv.linkState());
    TEST_ASSERT_EQUAL_UINT8(7, r.set.count());
}

// The set's eight are cameras, not bonds: a camera that keeps its own
// registration binds with the key store full, and nothing is removed for it.
static void a_camera_that_leaves_no_key_binds_with_the_key_store_full()
{
    TwoModelRig r;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        uint8_t raw[kCameraBondBytes];
        candidate((uint8_t)(0x10 * (i + 1))).bond.pack(raw);
        TEST_ASSERT_TRUE(keys.add(raw, kCameraBondBytes));
    }

    TEST_ASSERT_EQUAL(PairingStart::Started,
                      r.pairing.start(candidate(0x90, CameraModel::OsmoNano), r.now));
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(kCameraSlots, keys.bondCount(), "bonds were removed for a camera that needs none");
    TEST_ASSERT_EQUAL_UINT32(1, r.nano.connects);
}

// ---- A bind the camera's owner must approve ---------------------------------

// The camera answers "approval required" and the bridge waits: it sends
// nothing, the bind's 15 s bound stops applying, and an approval well past that
// bound still pairs. The approval here comes at about 25 s.
static void an_approval_given_inside_the_wait_pairs_the_camera()
{
    Rig r;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));
    r.drv.asksItsOwner();
    r.step(10);
    TEST_ASSERT_TRUE_MESSAGE(r.pairing.awaitingApproval(), "the sheet was not told the camera is asking");

    // Past the bind's bound, which a bind waiting on a person is not
    // spending -- the camera has answered.
    r.step(Pairing::kBindBoundMs + 5000);
    TEST_ASSERT_TRUE_MESSAGE(r.pairing.busy(), "the bind timed out on a bound it was not spending");
    TEST_ASSERT_TRUE(r.pairing.awaitingApproval());

    r.drv.ownerApproves(); // at about 25 s
    r.step(10);
    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
    TEST_ASSERT_FALSE(r.pairing.awaitingApproval());
    TEST_ASSERT_EQUAL_UINT8(1, r.pairing.pairedSlot());
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, r.active.activeSlot(), "the paired camera is not the active one");
}

// An owner's approval, second half: nobody answers. The wait is 30 s, counted
// from when the camera said it was asking and not from the bind's start, and it
// ends in BIND_TIMEOUT with no record made.
static void an_approval_never_given_times_out_at_thirty_seconds()
{
    Rig r;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));
    r.drv.asksItsOwner();
    r.step(10);

    r.step(Pairing::kApprovalWaitMs - 1000);
    TEST_ASSERT_TRUE_MESSAGE(r.pairing.busy(), "the wait ended early");

    r.step(2000);
    TEST_ASSERT_EQUAL(PairingOutcome::BindTimeout, r.pairing.outcome());
    TEST_ASSERT_FALSE(r.pairing.awaitingApproval());
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, r.set.count(), "a half-made record survived the timeout");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.drv.disconnects, "the link was left up");
}

// An owner's approval, first half: the owner declines. What a DECLINE looks
// like on the wire has never been measured -- no run has had anyone decline --
// so this is the reading the code takes and states: the camera closes the link,
// which is a dropped bind and BIND_FAILED. If the bench finds a decline carries
// a payload instead, this is the test that changes.
static void a_bind_the_owner_declines_is_bind_failed()
{
    Rig r;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));
    r.drv.asksItsOwner();
    r.step(10);
    TEST_ASSERT_TRUE(r.pairing.awaitingApproval());

    r.drv.waitingApprove = false;
    r.drv.loseConnection();
    r.step(10);

    TEST_ASSERT_EQUAL(PairingOutcome::BindFailed, r.pairing.outcome());
    TEST_ASSERT_FALSE(r.pairing.awaitingApproval());
    TEST_ASSERT_EQUAL_UINT8(0, r.set.count());
}

// A camera that takes its time before asking. The 30 s wait runs from the
// ASK and not from the bind's start, so a camera that asks at 14 s -- just
// inside the bind's bound -- is still waited for at 43 s. Pinned because the
// obvious wrong implementation, capping the whole bind at 30 s, passes every
// other test in this file.
static void the_approval_wait_runs_from_the_ask_and_not_the_start()
{
    Rig r;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));
    r.drv.answer = Answer::Silent; // the camera takes its time before answering

    r.step(Pairing::kBindBoundMs - 1000); // 14 s of the bind's bound spent
    TEST_ASSERT_TRUE_MESSAGE(r.pairing.busy(), "the bind timed out before the camera answered");
    TEST_ASSERT_FALSE(r.pairing.awaitingApproval());

    r.drv.asksItsOwner();
    r.step(10);
    TEST_ASSERT_TRUE(r.pairing.awaitingApproval());

    r.step(Pairing::kApprovalWaitMs - 1000); // 43 s from the start
    TEST_ASSERT_TRUE_MESSAGE(r.pairing.busy(), "the wait was capped at the bind's start, not the ask");

    r.drv.ownerApproves();
    r.step(10);
    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
}

// ---- A bind that spans two drivers ---------------------------------

// A GoPro is held and a Nano is bound: the release goes through the driver that
// HOLDS the camera, and the bind through the one the candidate's model names.
// With one driver in the image this case could not be written at all.
static void a_bind_releases_through_one_driver_and_binds_through_another()
{
    TwoModelRig r;
    r.holdGoPro();
    TEST_ASSERT_EQUAL_PTR(&r.gopro, r.active.driver());
    const uint32_t goproConnects = r.gopro.connects;

    TEST_ASSERT_EQUAL(PairingStart::Started,
                      r.pairing.start(candidate(0x40, CameraModel::OsmoNano), r.now));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.gopro.disconnects, "the held camera was not released");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(goproConnects, r.gopro.connects,
                                     "the GoPro's driver was asked to bind a Nano");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.nano.connects, "the Nano's driver did not bind it");

    r.step(10);
    TEST_ASSERT_EQUAL(PairingOutcome::Paired, r.pairing.outcome());
    TEST_ASSERT_EQUAL_UINT8(2, r.active.activeSlot());
    TEST_ASSERT_EQUAL_PTR_MESSAGE(&r.nano, r.active.driver(),
                                  "the paired camera is not held by its own driver");
    // The camera released for the bind is not put back.
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, r.gopro.ls);
}

static void a_failed_cross_model_bind_restores_through_the_released_cameras_driver()
{
    TwoModelRig r;
    r.holdGoPro();
    r.nano.answer = Answer::Refuses;

    TEST_ASSERT_EQUAL(PairingStart::Started,
                      r.pairing.start(candidate(0x40, CameraModel::OsmoNano), r.now));
    r.step(10); // the Nano refuses: the bind fails and Restoring begins
    TEST_ASSERT_TRUE_MESSAGE(r.pairing.busy(), "the restore did not begin");
    r.step(10); // the GoPro answers the restore

    TEST_ASSERT_EQUAL(PairingOutcome::BindFailed, r.pairing.outcome());
    // Restoring ran on the GoPro's driver -- a second connect on it -- and the
    // Nano's was not asked to reconnect a camera it never held.
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(2, r.gopro.connects, "the released camera was not put back");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.nano.connects, "the Nano's driver was asked again");
    TEST_ASSERT_EQUAL_UINT8(1, r.active.activeSlot());
    TEST_ASSERT_EQUAL_PTR(&r.gopro, r.active.driver());
}

// The outcome stays for the sheet, and a new start clears it.
static void an_outcome_is_kept_until_the_next_start()
{
    Rig r;
    r.bind(Answer::Refuses);
    r.step(60000);
    TEST_ASSERT_EQUAL(PairingOutcome::BindFailed, r.pairing.outcome());

    r.drv.answer = Answer::Silent;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(candidate(0x40), r.now));
    TEST_ASSERT_EQUAL(PairingOutcome::None, r.pairing.outcome());
}

// ---- The Pair sheet's requests and Remove Camera ----------------------------

// With the camera function off the scan is never asked and no bind starts.
static void requests_are_refused_while_the_camera_function_is_off()
{
    Rig r;
    TEST_ASSERT_EQUAL((int)SetupRefusal::CameraFunctionOff,
                      (int)CameraRequests::startDiscovery(false, r.set, r.scan, r.now));
    TEST_ASSERT_EQUAL((int)SetupRefusal::CameraFunctionOff,
                      (int)CameraRequests::pair(false, r.scan, r.pairing, candidate(0x40).bond, r.now));
    TEST_ASSERT_FALSE(r.pairing.busy());
    TEST_ASSERT_EQUAL(0, r.drv.connects);
}

// The scan opens, and a choice it never listed is refused before any bind.
static void a_choice_outside_the_open_scan_is_not_in_list()
{
    Rig r;
    TEST_ASSERT_EQUAL((int)SetupRefusal::None, (int)CameraRequests::startDiscovery(true, r.set, r.scan, r.now));
    TEST_ASSERT_EQUAL((int)SetupRefusal::NotInList,
                      (int)CameraRequests::pair(true, r.scan, r.pairing, candidate(0x40).bond, r.now));
    TEST_ASSERT_FALSE(r.pairing.busy());
    TEST_ASSERT_EQUAL(0, r.drv.connects);
}

// Removing the active camera drops its link, then the record, then the set's
// copy; an unpaired slot is refused and nothing moves.
static void removing_the_active_camera_releases_it_and_empties_its_slot()
{
    Rig r;
    r.bind();
    TEST_ASSERT_EQUAL(1, r.active.activeSlot());

    const CommitResult refused = CameraRequests::remove(r.runtime, r.active, r.set, 2);
    TEST_ASSERT_EQUAL((int)CommitStatus::Invalid, (int)refused.status);
    TEST_ASSERT_EQUAL(1, r.active.activeSlot());
    TEST_ASSERT_NOT_NULL(r.set.bySlot(1));

    TEST_ASSERT_TRUE(CameraRequests::remove(r.runtime, r.active, r.set, 1).ok());
    TEST_ASSERT_EQUAL(0, r.active.activeSlot());
    TEST_ASSERT_NULL(r.set.bySlot(1));
    TEST_ASSERT_FALSE(r.runtime.pairs().records[0].used());
    TEST_ASSERT_FALSE(r.reloadedPairs().records[0].used());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_selected_candidate_is_bound_paired_and_held);
    RUN_TEST(the_paired_camera_is_reconnected_after_a_loss);
    RUN_TEST(a_refused_bind_is_bind_failed_and_pairs_nothing);
    RUN_TEST(a_bind_with_no_answer_times_out_at_its_bound);
    RUN_TEST(an_answer_on_the_bound_is_not_a_timeout);
    RUN_TEST(a_record_that_does_not_commit_is_bind_failed_and_the_bond_goes);
    RUN_TEST(a_bind_that_bonds_and_is_then_refused_leaves_no_bond);
    RUN_TEST(a_bind_that_bonds_and_then_times_out_leaves_no_bond);
    RUN_TEST(a_failed_bind_leaves_a_paired_cameras_bond);
    RUN_TEST(an_entry_that_does_not_commit_is_still_paired);
    RUN_TEST(a_full_set_is_set_full_and_nothing_starts);
    RUN_TEST(a_held_camera_is_released_and_the_paired_camera_replaces_it);
    RUN_TEST(a_failed_or_timed_out_bind_reconnects_the_released_camera);
    RUN_TEST(a_released_camera_that_does_not_answer_stays_the_active_one);
    RUN_TEST(a_second_start_while_binding_is_refused);
    RUN_TEST(a_candidate_no_driver_in_the_image_serves_is_refused);
    RUN_TEST(a_full_key_store_with_a_slot_free_is_cleared_and_the_bind_runs);
    RUN_TEST(a_key_store_that_stays_full_refuses_before_anything_is_released);
    RUN_TEST(a_camera_that_leaves_no_key_binds_with_the_key_store_full);
    RUN_TEST(an_approval_given_inside_the_wait_pairs_the_camera);
    RUN_TEST(an_approval_never_given_times_out_at_thirty_seconds);
    RUN_TEST(a_bind_the_owner_declines_is_bind_failed);
    RUN_TEST(the_approval_wait_runs_from_the_ask_and_not_the_start);
    RUN_TEST(a_bind_releases_through_one_driver_and_binds_through_another);
    RUN_TEST(a_failed_cross_model_bind_restores_through_the_released_cameras_driver);
    RUN_TEST(an_outcome_is_kept_until_the_next_start);
    RUN_TEST(requests_are_refused_while_the_camera_function_is_off);
    RUN_TEST(a_choice_outside_the_open_scan_is_not_in_list);
    RUN_TEST(removing_the_active_camera_releases_it_and_empties_its_slot);
    return UNITY_END();
}
