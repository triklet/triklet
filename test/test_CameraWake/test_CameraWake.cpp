// A model's wake, on the seam: a model that wakes by connecting sends nothing,
// the Action 6's wake is one op carrying its broadcast, a connect asked to wake
// first carries the same broadcast, and the camera task hands a wake to the
// session's radio.
#include <string.h>

#include <unity.h>

#include "GoProDriver.h"
#include "NanoDriver.h"
#include "RsdkDriver.h"
#include "RsdkProtocol.h"
#include "SessionRig.h"

void setUp() {}
void tearDown() {}

namespace
{
// The bench Action 6, 88:29:85:DC:30:D2, as the stack holds it, and the
// broadcast its codec writes for it; test_Rsdk holds the bytes the rig woke
// the camera with.
const uint8_t kCamera[6] = {0xd2, 0x30, 0xdc, 0x85, 0x29, 0x88};

struct WakeAdvert
{
    uint8_t frame[kRsdkWakeAdvertBytes];
    uint8_t len;
    WakeAdvert()
        : len(rsdkWakeAdvert(kCamera, frame)) {}
};
const WakeAdvert kWake;

template <class R>
CameraOp opOf(R &r, CameraOp::Kind kind)
{
    CameraOp op;
    TEST_ASSERT_TRUE(r.take(op));
    TEST_ASSERT_TRUE(op.kind == kind);
    return op;
}

BleBond camera()
{
    BleBond b;
    memcpy(b.addr, kCamera, 6);
    return b;
}

struct Rig : SessionRig<RsdkDriver>
{
    explicit Rig(bool attached = true)
        : SessionRig(2, 3, CameraModel::OsmoAction6, camera(), attached) {}
};

struct RecordingSession : BleSession
{
    CameraOp woke{};
    uint8_t wakes = 0;

    void workerStep() override {}
    void doConnect(const CameraOp &) override {}
    void doDisconnect() override {}
    void doWake(const CameraOp &op) override
    {
        woke = op;
        wakes++;
    }
    bool dialOvertaken() const override { return false; }
};
} // namespace

// The rig hands the session no board address: the broadcast goes out from the
// radio's own and names only the camera.
void the_action6_wake_is_one_op_carrying_wkp_and_the_cameras_address()
{
    Rig r;
    TEST_ASSERT_TRUE(r.driver.wake(r.record, 0));

    CameraOp op = opOf(r, CameraOp::Kind::Wake);
    TEST_ASSERT_EQUAL_UINT8(2, op.session);
    TEST_ASSERT_EQUAL_UINT8(kWake.len, op.len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kWake.frame, op.frame, kWake.len);
    TEST_ASSERT_FALSE(r.take(op));
}

void a_wake_opens_no_link_and_raises_no_event()
{
    Rig r;
    TEST_ASSERT_TRUE(r.driver.wake(r.record, 0));
    r.driver.update(10);

    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.linkState() == CameraLinkState::Idle);
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
}

void nothing_is_posted_before_the_worker_runs()
{
    Rig r(false);
    TEST_ASSERT_FALSE(r.driver.wake(r.record, 0));
}

void a_record_of_another_protocol_is_not_woken()
{
    Rig r;
    r.record.model = CameraModel::GoPro;
    TEST_ASSERT_FALSE(r.driver.wake(r.record, 0));

    CameraOp op;
    TEST_ASSERT_FALSE(r.take(op));
}

void a_model_woken_by_its_connection_sends_nothing()
{
    SessionRig<GoProDriver> gopro(0, 0, CameraModel::GoPro, camera());
    SessionRig<NanoDriver> nano(1, 1, CameraModel::OsmoNano, camera());
    TEST_ASSERT_FALSE(gopro.driver.wake(gopro.record, 0));
    TEST_ASSERT_FALSE(nano.driver.wake(nano.record, 0));

    CameraOp op;
    TEST_ASSERT_FALSE(gopro.take(op));
    TEST_ASSERT_FALSE(nano.take(op));
}

void a_connect_asked_to_wake_first_carries_the_broadcast()
{
    Rig r;
    r.driver.connect(r.record, 0, /*wakeFirst=*/true);
    const CameraOp op = opOf(r, CameraOp::Kind::Connect);
    TEST_ASSERT_EQUAL_UINT8(kWake.len, op.len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kWake.frame, op.frame, kWake.len);
    TEST_ASSERT_TRUE(r.driver.linkState() == CameraLinkState::Connecting);
}

void a_connect_not_asked_to_wake_carries_none()
{
    Rig r;
    r.driver.connect(r.record, 0, /*wakeFirst=*/false);
    TEST_ASSERT_EQUAL_UINT8(0, opOf(r, CameraOp::Kind::Connect).len);
}

void a_bind_carries_no_wake()
{
    // A camera being bound was just heard by discovery's scan: it is awake.
    Rig r;
    r.driver.bind(r.record, 0);
    TEST_ASSERT_EQUAL_UINT8(0, opOf(r, CameraOp::Kind::Connect).len);
}

void a_model_woken_by_its_connection_dials_as_before()
{
    SessionRig<GoProDriver> gopro(0, 0, CameraModel::GoPro, camera());
    SessionRig<NanoDriver> nano(1, 1, CameraModel::OsmoNano, camera());
    gopro.driver.connect(gopro.record, 0, /*wakeFirst=*/true);
    nano.driver.connect(nano.record, 0, /*wakeFirst=*/true);
    TEST_ASSERT_EQUAL_UINT8(0, opOf(gopro, CameraOp::Kind::Connect).len);
    TEST_ASSERT_EQUAL_UINT8(0, opOf(nano, CameraOp::Kind::Connect).len);
}

void the_camera_task_hands_a_wake_to_its_session()
{
    Rig r;
    TEST_ASSERT_TRUE(r.driver.wake(r.record, 0));
    RecordingSession first;
    RecordingSession action6;
    RecordingSession third;
    BleSession *sessions[] = {&first, &third, &action6};
    cameraTaskTurn(r.ops, sessions, 3, 0);

    TEST_ASSERT_EQUAL_UINT8(0, first.wakes);
    TEST_ASSERT_EQUAL_UINT8(0, third.wakes);
    TEST_ASSERT_EQUAL_UINT8(1, action6.wakes);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kWake.frame, action6.woke.frame, kWake.len);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_action6_wake_is_one_op_carrying_wkp_and_the_cameras_address);
    RUN_TEST(a_wake_opens_no_link_and_raises_no_event);
    RUN_TEST(nothing_is_posted_before_the_worker_runs);
    RUN_TEST(a_record_of_another_protocol_is_not_woken);
    RUN_TEST(a_model_woken_by_its_connection_sends_nothing);
    RUN_TEST(a_connect_asked_to_wake_first_carries_the_broadcast);
    RUN_TEST(a_connect_not_asked_to_wake_carries_none);
    RUN_TEST(a_bind_carries_no_wake);
    RUN_TEST(a_model_woken_by_its_connection_dials_as_before);
    RUN_TEST(the_camera_task_hands_a_wake_to_its_session);
    return UNITY_END();
}
