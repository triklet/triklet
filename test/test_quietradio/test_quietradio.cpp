#include <string.h>

#include <unity.h>

#include "ActiveCamera.h"
#include "CameraActions.h"
#include "CameraBond.h"
#include "CameraPump.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "CameraTruth.h"
#include "NullDriver.h"

void setUp() {}
void tearDown() {}

namespace
{

struct FakeDriver : NullDriver
{
    CameraLinkState ls = CameraLinkState::Idle;
    uint8_t attempt = 0;
    bool present[kCameraSlots + 1] = {};
    uint32_t connects = 0;
    uint32_t disconnects = 0;
    bool pending = false;
    CameraLinkEvent event = CameraLinkEvent::Failed;
    bool answers = true;

    CameraScan *scan = nullptr;
    const CameraSet *set = nullptr;
    CameraReadiness heard = CameraReadiness::Unknown;

    CameraProtocol protocol() const override { return CameraProtocol::OpenGoPro; }
    void connect(const CameraRecord &r, uint32_t, bool) override
    {
        attempt = r.slot;
        ls = CameraLinkState::Connecting;
        connects++;
    }
    void disconnect() override
    {
        ls = CameraLinkState::Idle;
        disconnects++;
    }
    CameraLinkState linkState() const override { return ls; }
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
        if (ls == CameraLinkState::Connecting && answers)
        {
            const bool ok = present[attempt];
            ls = ok ? CameraLinkState::Connected : CameraLinkState::Idle;
            pending = true;
            event = ok ? CameraLinkEvent::Connected : CameraLinkEvent::Failed;
        }
    }
    CameraReadiness advertReadiness(const AdvertFacts &) const override { return heard; }
    bool holds(const CameraRecord &r) const override
    {
        return ls == CameraLinkState::Connected && attempt == r.slot;
    }

    void advertise(uint8_t slot, uint32_t now, CameraReadiness r)
    {
        BleAdvert a = {};
        TEST_ASSERT_TRUE(BleBond::unpack(*set->bySlot(slot), a.bond));
        a.ms = now;
        heard = r;
        scan->hear(a);
        heard = CameraReadiness::Unknown;
    }
};

const uint32_t kWindow = 30000;
const CameraReadiness kAwake = CameraReadiness::Awake;
const CameraReadiness kAsleep = CameraReadiness::Asleep;
using LS = ActiveCamera::LazyState;

uint8_t restore(CameraSet &set, uint8_t addrByte)
{
    CameraRecord r;
    r.slot = set.freeSlot();
    r.model = CameraModel::GoPro;
    BleBond b;
    b.addr[0] = addrByte;
    for (uint8_t i = 1; i < 6; i++)
        b.addr[i] = (uint8_t)(i + 1);
    b.type = 1;
    r.bondLen = b.pack(r.bond);
    strcpy(r.cameraName, "Cam");
    strcpy(r.osdName, "CAM");
    return set.restore(r);
}

struct Rig
{
    FakeDriver drv;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    ActiveCamera ac;
    CameraTruth truth;
    CameraActions actions;
    uint32_t now;

    explicit Rig(bool lazy)
        : scan(drivers), set(scan, kWindow), ac(set, drivers), actions(ac, truth), now(1000)
    {
        drivers.add(drv);
        drv.scan = &scan;
        drv.set = &set;
        ac.setLazy(lazy);
    }

    void pass(uint32_t ms = 10)
    {
        now += ms;
        cameraUpdate(ac, actions, truth, now, false);
    }

    void boot(uint8_t cameras, CameraReadiness r)
    {
        for (uint8_t i = 0; i < cameras; i++)
        {
            restore(set, (uint8_t)(0x10 + i));
            drv.present[i + 1] = true;
        }
        ac.begin();
        pass();
        for (uint8_t i = 0; i < cameras; i++)
            drv.advertise((uint8_t)(i + 1), now, r);
        pass();
        pass();
        pass();
    }

    void quiet(bool on) { ac.setQuiet(on, now); }

    void passFor(uint32_t ms)
    {
        for (uint32_t t = 0; t < ms; t += 1000)
            pass(1000);
    }
};

} // namespace

void the_update_closes_the_link_with_no_loss_and_dials_nothing()
{
    Rig r(false);
    r.boot(1, kAwake);
    TEST_ASSERT_TRUE(r.ac.connected());
    r.quiet(true);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.disconnects);
    TEST_ASSERT_TRUE(r.ac.linkState() == CameraLinkState::Idle);
    r.passFor(120000);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::None);
}

void a_failed_update_reconnects_at_once_with_the_lazy_start_off()
{
    Rig r(false);
    r.boot(1, kAwake);
    r.quiet(true);
    r.passFor(5000);
    r.quiet(false);
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(2, r.drv.connects);
    r.pass();
    TEST_ASSERT_TRUE(r.ac.connected());
}

void a_dial_in_flight_is_closed_too()
{
    Rig r(false);
    r.drv.answers = false;
    r.boot(1, kAwake);
    TEST_ASSERT_TRUE(r.ac.linkState() == CameraLinkState::Connecting);
    r.quiet(true);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.disconnects);
    r.passFor(10000);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
}

void with_the_lazy_start_on_the_camera_is_reconnected_once_heard_after_the_update()
{
    Rig r(true);
    r.boot(1, kAwake);
    TEST_ASSERT_TRUE(r.ac.connected());
    r.quiet(true);
    r.passFor(5000);
    r.quiet(false);
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Unheard);
    r.drv.advertise(1, r.now, kAwake);
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(2, r.drv.connects);
}

void with_the_lazy_start_on_a_camera_in_standby_stays_in_standby()
{
    Rig r(true);
    r.boot(1, kAsleep);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    r.quiet(true);
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.disconnects);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::None);
    r.quiet(false);
    r.drv.advertise(1, r.now, kAsleep);
    r.pass();
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects);
}

void the_update_drops_a_carried_press_and_carries_none()
{
    Rig r(true);
    r.drv.answers = false;
    r.boot(1, kAsleep);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    TEST_ASSERT_TRUE(r.ac.pendingRecord());
    r.quiet(true);
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.disconnects);
    TEST_ASSERT_FALSE(r.ac.wakeForRecord(r.now));
    TEST_ASSERT_FALSE(r.ac.wakeForTrigger(r.now));
    r.passFor(5000);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
}

void switch_camera_does_nothing_while_the_update_holds()
{
    Rig r(false);
    r.boot(2, kAwake);
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    r.quiet(true);
    r.ac.switchCamera(r.now);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_update_closes_the_link_with_no_loss_and_dials_nothing);
    RUN_TEST(a_failed_update_reconnects_at_once_with_the_lazy_start_off);
    RUN_TEST(a_dial_in_flight_is_closed_too);
    RUN_TEST(with_the_lazy_start_on_the_camera_is_reconnected_once_heard_after_the_update);
    RUN_TEST(with_the_lazy_start_on_a_camera_in_standby_stays_in_standby);
    RUN_TEST(the_update_drops_a_carried_press_and_carries_none);
    RUN_TEST(switch_camera_does_nothing_while_the_update_holds);
    return UNITY_END();
}
