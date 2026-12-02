// Lazy camera start (a camera woken by Record alone) in ActiveCamera and the
// camera pass: the standby table (awake connects, asleep stands by, unheard is
// offline, nothing redialled blind), the one Record press carried across a
// wake and resolved on the mode the camera reports, its clears, Switch
// Camera, and the preference off.

#include <string.h>

#include <unity.h>

#include "ActiveCamera.h"
#include "CameraActions.h"
#include "CameraBond.h"
#include "CameraProfile.h"
#include "CameraPump.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "CameraTruth.h"

void setUp() {}
void tearDown() {}

namespace
{

struct FakeDriver : public CameraDriver
{
    CameraLinkState ls = CameraLinkState::Idle;
    uint8_t attempt = 0;
    bool present[kCameraSlots + 1] = {};
    uint32_t connects = 0;
    bool pending = false;
    CameraLinkEvent event = CameraLinkEvent::Failed;
    CameraTelemetry queue[8];
    uint8_t queued = 0;
    RecordDecision sent = RecordDecision::None;
    uint32_t sends = 0;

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
    void disconnect() override { ls = CameraLinkState::Idle; }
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
        if (ls == CameraLinkState::Connecting)
        {
            const bool ok = present[attempt];
            ls = ok ? CameraLinkState::Connected : CameraLinkState::Idle;
            pending = true;
            event = ok ? CameraLinkEvent::Connected : CameraLinkEvent::Failed;
        }
    }
    void loseConnection()
    {
        ls = CameraLinkState::Idle;
        pending = true;
        event = CameraLinkEvent::Lost;
    }
    void report(CameraTelemetry::Field f, uint32_t v)
    {
        CameraTelemetry t;
        t.field = f;
        t.value = v;
        queue[queued++] = t;
    }
    bool takeTelemetry(CameraTelemetry &out) override
    {
        if (queued == 0)
            return false;
        out = queue[0];
        for (uint8_t i = 1; i < queued; i++)
            queue[i - 1] = queue[i];
        queued--;
        return true;
    }
    bool sendRecord(RecordDecision d, uint32_t) override
    {
        if (ls != CameraLinkState::Connected)
            return false;
        sent = d;
        sends++;
        return true;
    }
    bool sendMode(CameraMode, uint32_t) override { return false; }
    bool commandPending() const override { return false; }
    bool takeCommandOutcome(CameraCommand &, CameraCommandOutcome &) override { return false; }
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
const CameraReadiness kUnknown = CameraReadiness::Unknown;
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

    // The camera pass as the firmware runs it.
    void pass(uint32_t ms = 10)
    {
        now += ms;
        cameraUpdate(ac, actions, truth, now, false);
    }

    // Power-up with the cameras heard as given; the listening ends once every
    // camera has been heard, and selection follows.
    void boot(uint8_t cameras, CameraReadiness r1, CameraReadiness r2 = kUnknown)
    {
        for (uint8_t i = 0; i < cameras; i++)
        {
            restore(set, (uint8_t)(0x10 + i));
            drv.present[i + 1] = true;
        }
        ac.begin();
        pass();
        drv.advertise(1, now, r1);
        if (cameras > 1)
            drv.advertise(2, now, r2);
        pass();
        pass();
        pass();
    }

    // Heard every second for `ms`, as the status scan keeps hearing it.
    void hearFor(uint8_t slot, CameraReadiness r, uint32_t ms)
    {
        for (uint32_t t = 0; t < ms; t += 1000)
        {
            drv.advertise(slot, now, r);
            pass(1000);
        }
    }

    // The camera answers its connect and reports its mode.
    void reportsMode(CameraMode m)
    {
        drv.report(CameraTelemetry::Field::Mode, (uint32_t)m);
        drv.report(CameraTelemetry::Field::Recording, 0);
    }
};

} // namespace

void off_an_asleep_camera_is_connected_as_before()
{
    Rig r(false);
    r.boot(1, kAsleep);
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::None);
    TEST_ASSERT_FALSE(r.ac.wakeForRecord(r.now));
}

void on_an_asleep_camera_is_selected_and_stands_by()
{
    Rig r(true);
    r.boot(1, kAsleep);
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot()); // selection is unchanged and immediate
    r.hearFor(1, kAsleep, 120000);                 // two minutes, still heard asleep
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
}

void on_an_awake_camera_is_connected()
{
    Rig r(true);
    r.boot(1, kAwake);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::None);
}

void on_a_standby_camera_heard_awake_is_connected_with_no_press()
{
    Rig r(true);
    r.boot(1, kAsleep);
    r.hearFor(1, kAsleep, 3000);
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects);
    r.drv.advertise(1, r.now, kAwake); // the pilot pressed the camera's button
    r.pass();
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
    TEST_ASSERT_TRUE(r.ac.connected());
}

void on_a_camera_never_read_stands_by_rather_than_being_dialled()
{
    // A Nano heard only by a passive scan: no reading, so no dial, which could wake it.
    Rig r(true);
    r.boot(1, kUnknown);
    r.hearFor(1, kUnknown, 5000);
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
}

void on_a_reading_survives_an_advertisement_that_says_nothing()
{
    // An active scan's advertisement and response arrive apart: the one with
    // no state must not undo the reading.
    Rig r(true);
    r.boot(1, kAsleep);
    r.hearFor(1, kUnknown, 5000);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_TRUE(r.set.seenReading(*r.set.bySlot(1), r.now).known == kAsleep);
}

void on_a_link_less_camera_unheard_for_fifteen_seconds_reads_offline()
{
    Rig r(true);
    r.boot(1, kAsleep);
    r.pass(14000);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    r.pass(1000);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Unheard);
    r.drv.advertise(1, r.now, kAsleep);
    r.pass();
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects);
}

void on_a_lost_link_is_not_redialled_until_the_camera_is_heard_again()
{
    Rig r(true);
    r.boot(1, kAwake);
    TEST_ASSERT_TRUE(r.ac.connected());
    r.pass(20000); // connected: not advertising, and not offline for it
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::None);
    r.drv.loseConnection();
    r.pass();
    for (int i = 0; i < 20; i++)
        r.pass(1000); // well past any backoff
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Unheard);
    r.drv.advertise(1, r.now, kAsleep); // it went to sleep
    r.pass();
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
    r.drv.advertise(1, r.now, kAwake);
    r.pass();
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(2, r.drv.connects);
}

void on_after_a_loss_a_reading_from_before_it_does_not_count()
{
    // Heard awake, connected, lost; an advertisement with no state arrives:
    // heard, but not read, so not dialled on the stale "awake".
    Rig r(true);
    r.boot(1, kAwake);
    r.drv.loseConnection();
    r.pass();
    r.drv.advertise(1, r.now, kUnknown);
    r.pass(6000);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Unheard);
}

void off_a_lost_link_is_redialled_as_before()
{
    Rig r(false);
    r.boot(1, kAwake);
    r.drv.loseConnection();
    for (int i = 0; i < 10; i++)
        r.pass(1000);
    TEST_ASSERT_TRUE(r.drv.connects >= 2);
}

void a_record_switch_in_standby_wakes_the_camera_and_starts_in_video()
{
    Rig r(true);
    r.boot(1, kAsleep);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Waking);
    r.pass(); // dials
    r.pass(); // connected
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_TRUE(r.ac.pendingRecord()); // no mode reported yet
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Waking);
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.sends);
    r.reportsMode(CameraMode::Video);
    r.pass();
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sends);
    TEST_ASSERT_TRUE(r.drv.sent == RecordDecision::Start);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::None);
}

void a_carried_press_in_photo_takes_one_capture()
{
    Rig r(true);
    r.boot(1, kAsleep);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    r.pass();
    r.reportsMode(CameraMode::Photo);
    r.pass();
    TEST_ASSERT_TRUE(r.drv.sent == RecordDecision::Still);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sends);
}

void a_carried_press_in_another_mode_is_lost_and_the_camera_left_awake()
{
    Rig r(true);
    r.boot(1, kAsleep);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    r.pass();
    r.reportsMode(CameraMode::Other);
    r.pass();
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.sends);
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());
    TEST_ASSERT_TRUE(r.ac.connected());
}

void a_carried_press_expires_after_ten_seconds()
{
    Rig r(true);
    r.boot(1, kAsleep);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    r.pass();
    r.pass(9970);
    TEST_ASSERT_TRUE(r.ac.pendingRecord());
    r.pass(20);
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    r.reportsMode(CameraMode::Video);
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.sends); // nothing carried past the limit
    TEST_ASSERT_TRUE(r.ac.connected());       // and the camera is left as it is
}

void a_carried_press_ends_with_a_failed_connect()
{
    Rig r(true);
    r.boot(1, kAsleep);
    r.drv.present[1] = false; // out of range
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    r.pass();
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Unheard);
    r.drv.present[1] = true;
    r.pass(500); // a reading counts only if it is newer than the failure
    r.drv.advertise(1, r.now, kAsleep);
    r.pass();
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects); // nothing carried when it returns
}

void a_record_switch_on_an_unheard_camera_also_wakes_it()
{
    Rig r(true);
    r.boot(1, kAsleep);
    r.pass(16000);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Unheard);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
}

void the_wake_is_not_held_back_by_an_earlier_failure()
{
    Rig r(true);
    r.boot(1, kAsleep);
    r.drv.present[1] = false;
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    r.pass(); // failed: the reconnect backoff now runs
    r.drv.present[1] = true;
    r.pass(500);
    r.drv.advertise(1, r.now, kAsleep);
    r.pass();
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass(); // dialled at once, no backoff
    TEST_ASSERT_EQUAL_UINT32(2, r.drv.connects);
}

void only_one_press_is_carried()
{
    Rig r(true);
    r.boot(1, kAsleep);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    TEST_ASSERT_FALSE(r.ac.wakeForRecord(r.now));
}

void nothing_wakes_a_camera_that_is_connected_or_about_to_be()
{
    Rig r(true);
    r.boot(1, kAwake);
    TEST_ASSERT_FALSE(r.ac.wakeForRecord(r.now));
}

void a_trigger_press_in_standby_wakes_the_camera_and_starts_in_video()
{
    Rig r(true);
    r.boot(1, kAsleep);
    cameraRecordPress(r.ac, r.actions, r.now);
    TEST_ASSERT_TRUE(r.ac.pendingTrigger());
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Waking);
    r.pass(); // dials
    r.pass(); // connected
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.connects);
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.sends);
    r.reportsMode(CameraMode::Video);
    r.pass();
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sends);
    TEST_ASSERT_TRUE(r.drv.sent == RecordDecision::Start);
}

void a_carried_trigger_press_in_photo_takes_one_capture()
{
    Rig r(true);
    r.boot(1, kAsleep);
    cameraRecordPress(r.ac, r.actions, r.now);
    r.pass();
    r.pass();
    r.reportsMode(CameraMode::Photo);
    r.pass();
    TEST_ASSERT_TRUE(r.drv.sent == RecordDecision::Still);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sends);
}

void a_carried_trigger_press_in_video_waits_for_the_recording_state()
{
    Rig r(true);
    r.boot(1, kAsleep);
    cameraRecordPress(r.ac, r.actions, r.now);
    r.pass();
    r.pass();
    r.drv.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    r.pass();
    TEST_ASSERT_TRUE(r.ac.pendingTrigger()); // start or stop is the camera's word
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.sends);
    r.drv.report(CameraTelemetry::Field::Recording, 0);
    r.pass();
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    TEST_ASSERT_TRUE(r.drv.sent == RecordDecision::Start);
}

void a_second_trigger_press_while_one_is_carried_is_lost()
{
    Rig r(true);
    r.boot(1, kAsleep);
    cameraRecordPress(r.ac, r.actions, r.now);
    r.pass();
    cameraRecordPress(r.ac, r.actions, r.now); // the camera is not available yet
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());
    r.pass();
    r.reportsMode(CameraMode::Video);
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sends); // one start, not a start and a stop
    TEST_ASSERT_TRUE(r.drv.sent == RecordDecision::Start);
}

void a_trigger_press_on_a_connected_camera_goes_to_the_actions()
{
    Rig r(true);
    r.boot(1, kAwake);
    r.reportsMode(CameraMode::Video);
    r.pass();
    cameraRecordPress(r.ac, r.actions, r.now);
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    TEST_ASSERT_TRUE(r.drv.sent == RecordDecision::Start);
}

void switch_camera_drops_the_press_and_never_wakes_the_camera_it_lands_on()
{
    Rig r(true);
    r.boot(2, kAsleep, kAsleep);
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    r.pass();
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
}

void switch_camera_onto_an_awake_camera_connects_and_onto_an_unheard_one_is_offline()
{
    {
        Rig r(true);
        r.boot(2, kAsleep, kAwake);
        // An awake camera outranks an asleep one in selection: slot 2 is active.
        TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());
        TEST_ASSERT_TRUE(r.ac.connected());
        r.ac.switchCamera(r.now);
        TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
        r.pass();
        TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
        r.drv.advertise(2, r.now, kAwake);
        r.ac.switchCamera(r.now);
        r.pass();
        r.pass();
        TEST_ASSERT_TRUE(r.ac.connected());
    }
    {
        Rig r(true);
        r.boot(2, kAsleep, kAsleep);
        r.hearFor(1, kAsleep, 16000); // slot 2 falls silent
        r.ac.switchCamera(r.now);
        r.pass();
        TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Unheard);
    }
}

void removal_and_adoption_drop_a_carried_press()
{
    Rig r(true);
    r.boot(1, kAsleep);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.ac.clearActive();
    TEST_ASSERT_FALSE(r.ac.pendingRecord());

    Rig s(true);
    s.boot(1, kAsleep);
    TEST_ASSERT_TRUE(s.ac.wakeForRecord(s.now));
    s.ac.adopt(1);
    TEST_ASSERT_FALSE(s.ac.pendingRecord());
}

void the_drop_hook_ends_a_carried_press()
{
    // What Setup entry and a Record Switch's leaving edge call.
    Rig r(true);
    r.boot(1, kAsleep);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.ac.dropPendingRecord();
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    r.pass();
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects); // dropped before its dial: not woken
}

void a_record_edge_is_carried_in_standby_and_its_leaving_edge_drops_it()
{
    Rig r(true);
    r.boot(1, kAsleep);
    cameraRecordEdge(r.ac, r.actions, true, r.now);
    TEST_ASSERT_TRUE(r.ac.pendingRecord());
    cameraRecordEdge(r.ac, r.actions, false, r.now);
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    r.pass();
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects);
}

void a_record_edge_on_a_connected_camera_goes_to_the_actions()
{
    Rig r(true);
    r.boot(1, kAwake);
    r.reportsMode(CameraMode::Video);
    r.pass();
    cameraRecordEdge(r.ac, r.actions, true, r.now);
    TEST_ASSERT_FALSE(r.ac.pendingRecord());
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sends);
    TEST_ASSERT_TRUE(r.drv.sent == RecordDecision::Start);
}

void both_claimed_protocols_advertise_their_readiness()
{
    TEST_ASSERT_TRUE(advertisesReadiness(CameraModel::GoPro));
    TEST_ASSERT_TRUE(advertisesReadiness(CameraModel::OsmoNano));
    TEST_ASSERT_FALSE(advertisesReadiness(CameraModel::Unknown));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(off_an_asleep_camera_is_connected_as_before);
    RUN_TEST(on_an_asleep_camera_is_selected_and_stands_by);
    RUN_TEST(on_an_awake_camera_is_connected);
    RUN_TEST(on_a_standby_camera_heard_awake_is_connected_with_no_press);
    RUN_TEST(on_a_camera_never_read_stands_by_rather_than_being_dialled);
    RUN_TEST(on_a_reading_survives_an_advertisement_that_says_nothing);
    RUN_TEST(on_a_link_less_camera_unheard_for_fifteen_seconds_reads_offline);
    RUN_TEST(on_a_lost_link_is_not_redialled_until_the_camera_is_heard_again);
    RUN_TEST(on_after_a_loss_a_reading_from_before_it_does_not_count);
    RUN_TEST(off_a_lost_link_is_redialled_as_before);
    RUN_TEST(a_record_switch_in_standby_wakes_the_camera_and_starts_in_video);
    RUN_TEST(a_carried_press_in_photo_takes_one_capture);
    RUN_TEST(a_carried_press_in_another_mode_is_lost_and_the_camera_left_awake);
    RUN_TEST(a_carried_press_expires_after_ten_seconds);
    RUN_TEST(a_carried_press_ends_with_a_failed_connect);
    RUN_TEST(a_record_switch_on_an_unheard_camera_also_wakes_it);
    RUN_TEST(the_wake_is_not_held_back_by_an_earlier_failure);
    RUN_TEST(only_one_press_is_carried);
    RUN_TEST(nothing_wakes_a_camera_that_is_connected_or_about_to_be);
    RUN_TEST(a_trigger_press_in_standby_wakes_the_camera_and_starts_in_video);
    RUN_TEST(a_carried_trigger_press_in_photo_takes_one_capture);
    RUN_TEST(a_carried_trigger_press_in_video_waits_for_the_recording_state);
    RUN_TEST(a_second_trigger_press_while_one_is_carried_is_lost);
    RUN_TEST(a_trigger_press_on_a_connected_camera_goes_to_the_actions);
    RUN_TEST(switch_camera_drops_the_press_and_never_wakes_the_camera_it_lands_on);
    RUN_TEST(switch_camera_onto_an_awake_camera_connects_and_onto_an_unheard_one_is_offline);
    RUN_TEST(removal_and_adoption_drop_a_carried_press);
    RUN_TEST(the_drop_hook_ends_a_carried_press);
    RUN_TEST(a_record_edge_is_carried_in_standby_and_its_leaving_edge_drops_it);
    RUN_TEST(a_record_edge_on_a_connected_camera_goes_to_the_actions);
    RUN_TEST(both_claimed_protocols_advertise_their_readiness);
    return UNITY_END();
}
