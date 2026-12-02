// Pairing while a connection is held, under the lazy camera start: a failed
// bind puts the camera it released back in the state it held. A connected
// camera is reconnected, as without the lazy start; one that was not connected
// (in standby, or offline) is made active again with no connection, so the
// restore wakes nothing.

#include <unity.h>

#include "ActiveCamera.h"
#include "CameraBond.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "ConfigRuntime.h"
#include "MemoryBlobStore.h"
#include "Pairing.h"
#include "RuntimePersist.h"
#include "ScriptedKeyStore.h"

void setUp()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
}
void tearDown() {}

namespace
{

// Binds and reconnects answer as `answer` and `restoreAnswer` say: a candidate
// has no slot, a paired camera does.
struct FakeDriver : public CameraDriver
{
    bool bindConnects = true;
    CameraLinkState ls = CameraLinkState::Idle;
    CameraRecord last;
    uint32_t connects = 0;
    bool pending = false;
    CameraLinkEvent event = CameraLinkEvent::Failed;

    CameraProtocol protocol() const override { return CameraProtocol::OpenGoPro; }
    void connect(const CameraRecord &r, uint32_t, bool) override
    {
        last = r;
        connects++;
        ls = CameraLinkState::Connecting;
    }
    void disconnect() override { ls = CameraLinkState::Idle; }
    CameraLinkState linkState() const override { return ls; }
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
    void update(uint32_t) override
    {
        if (ls != CameraLinkState::Connecting)
            return;
        const bool ok = last.slot != 0 || bindConnects;
        if (ok && last.slot == 0)
            keys.add(last.bond, last.bondLen); // a bind stores the key
        ls = ok ? CameraLinkState::Connected : CameraLinkState::Idle;
        pending = true;
        event = ok ? CameraLinkEvent::Connected : CameraLinkEvent::Failed;
    }
    void loseConnection()
    {
        ls = CameraLinkState::Idle;
        pending = true;
        event = CameraLinkEvent::Lost;
    }
    void bind(const CameraRecord &r, uint32_t now) override { connect(r, now, false); }
    bool takeTelemetry(CameraTelemetry &) override { return false; }
    bool sendRecord(RecordDecision, uint32_t) override { return false; }
    bool sendMode(CameraMode, uint32_t) override { return false; }
    bool commandPending() const override { return false; }
    bool takeCommandOutcome(CameraCommand &, CameraCommandOutcome &) override { return false; }
};

DiscoveryCandidate candidate(uint8_t addrByte)
{
    DiscoveryCandidate c;
    for (uint8_t i = 0; i < 6; i++)
        c.bond.addr[i] = (uint8_t)(addrByte + i);
    c.bond.type = 1;
    c.identity.model = CameraModel::GoPro;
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

    explicit Rig(bool lazy)
        : scan(drivers), set(scan, 5000), active(set, drivers), pairing(set, drivers, active, scan), now(1000)
    {
        persistRuntime = &runtime;
        drivers.add(drv);
        scan.enterSetup();
        runtime.begin();
        active.setLazy(lazy);
        // Camera A paired from the Pair sheet: active and connected.
        TEST_ASSERT_EQUAL(PairingStart::Started, pairing.start(candidate(0x40), now));
        step(10);
        TEST_ASSERT_FALSE(pairing.busy());
        TEST_ASSERT_EQUAL(1, active.activeSlot());
        TEST_ASSERT_EQUAL(CameraLinkState::Connected, drv.linkState());
    }

    void step(uint32_t ms)
    {
        now += ms;
        pairing.update(now);
    }

    // A's link goes and ActiveCamera takes the loss (with the lazy start on,
    // nothing redials it; off, the backoff is not yet due).
    void loseA()
    {
        drv.loseConnection();
        now += 10;
        active.update(now);
        TEST_ASSERT_EQUAL(CameraLinkState::Idle, drv.linkState());
    }

    // A second bind, refused by the candidate.
    void failedBind()
    {
        drv.bindConnects = false;
        TEST_ASSERT_EQUAL(PairingStart::Started, pairing.start(candidate(0x60), now));
        step(10); // refused
        step(10);
        step(10);
        TEST_ASSERT_FALSE(pairing.busy());
        TEST_ASSERT_EQUAL(PairingOutcome::BindFailed, pairing.outcome());
        TEST_ASSERT_EQUAL(1, active.activeSlot());
    }
};

} // namespace

void on_a_connected_camera_is_reconnected_after_a_failed_bind()
{
    Rig r(true);
    const uint32_t before = r.drv.connects;
    r.failedBind();
    TEST_ASSERT_EQUAL_UINT32(before + 2, r.drv.connects); // the bind, then the restore
    TEST_ASSERT_EQUAL(1, r.drv.last.slot);
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, r.drv.linkState());
}

void on_a_camera_not_connected_is_put_back_with_no_connection()
{
    Rig r(true);
    r.loseA();
    const uint32_t before = r.drv.connects;
    r.failedBind();
    TEST_ASSERT_EQUAL_UINT32(before + 1, r.drv.connects); // the bind alone
    TEST_ASSERT_EQUAL(0, r.drv.last.slot);                // and it was the candidate's
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, r.drv.linkState());
    TEST_ASSERT_FALSE(r.active.lazyState() == ActiveCamera::LazyState::None);
}

void off_a_camera_not_connected_is_dialled_back_as_before()
{
    Rig r(false);
    r.loseA();
    const uint32_t before = r.drv.connects;
    r.failedBind();
    TEST_ASSERT_EQUAL_UINT32(before + 2, r.drv.connects);
    TEST_ASSERT_EQUAL(1, r.drv.last.slot);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(on_a_connected_camera_is_reconnected_after_a_failed_bind);
    RUN_TEST(on_a_camera_not_connected_is_put_back_with_no_connection);
    RUN_TEST(off_a_camera_not_connected_is_dialled_back_as_before);
    return UNITY_END();
}
