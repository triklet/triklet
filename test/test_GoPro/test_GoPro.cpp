// GoProDriver's session on the loop, with the camera task played by the rig.
#include <string.h>

#include <unity.h>

#include "CameraProfile.h"
#include "CameraTruth.h"
#include "GoProDriver.h"
#include "GoProProtocol.h"
#include "SessionRig.h"

void setUp() {}
void tearDown() {}

namespace
{
// One general packet: [len][payload].
const uint8_t kHardwareInfoOk[] = {0x04, 0x3C, 0x00, 0x01, 0x3E};    // model 62, the HERO12 Black
const uint8_t kRegisterRsp[] = {0x05, 0x53, 0x00, 0x0A, 0x01, 0x01}; // encoding = 1
const uint8_t kShutterAck[] = {0x02, 0x01, 0x00};
const uint8_t kGroupRefused[] = {0x02, 0x3E, 0x01};
const uint8_t kGroupAck[] = {0x02, 0x3E, 0x00};
// The MISSION 1 Pro's two pushes as the camera sent them.
const uint8_t kMissionFlatPhoto[] = {0x05, 0x93, 0x00, 0x59, 0x01, 0x10};
const uint8_t kMissionFlatBurst[] = {0x0B, 0x93, 0x00, 0x22, 0x04, 0x00, 0x00, 0x5A, 0xC1, 0x59, 0x01, 0x13};

BleBond bondAt(uint8_t first)
{
    BleBond b;
    b.addr[0] = first;
    b.type = 1;
    return b;
}

struct Rig : SessionRig<GoProDriver>
{
    explicit Rig(bool attached = true, CameraModel model = CameraModel::GoPro)
        : SessionRig(0, 1, model, bondAt(0x11), attached), model(model) {}

    CameraModel model;
    CameraOp liveOp; // the last frame live() saw leave at Live

    // Whether that frame was Get Preset Status.
    bool askedPresets() const
    {
        uint8_t frame[12];
        const uint8_t n = goproBuildGetPresetStatus(frame, sizeof frame);
        return liveOp.len == n && memcmp(frame, liveOp.frame, n) == 0;
    }

    void notify(GoProDriver::Handle from, const uint8_t *packet, size_t len)
    {
        TEST_ASSERT_TRUE(driver.notifications().push(from, packet, len));
    }

    // Connect, come up, and answer Get Hardware Info naming `reportedId`.
    void named(uint32_t now, uint8_t reportedId)
    {
        driver.connect(record, now, false);
        dialled();
        driver.update(now);
        TEST_ASSERT_EQUAL_UINT8(1, written(now));
        uint8_t hardwareInfo[sizeof kHardwareInfoOk];
        memcpy(hardwareInfo, kHardwareInfoOk, sizeof hardwareInfo);
        hardwareInfo[4] = reportedId;
        notify(GoProDriver::CommandRsp, hardwareInfo, sizeof hardwareInfo);
        driver.update(now + 1);
    }

    // Connect, come up, answer the handshake: the session is live at `now`.
    void live(uint32_t now)
    {
        named(now, (uint8_t)cameraModelFacts(model).reportedId);
        TEST_ASSERT_EQUAL_UINT8(1, written(now + 1));
        notify(GoProDriver::QueryRsp, kRegisterRsp, sizeof kRegisterRsp);
        driver.update(now + 2);
        CameraLinkEvent ev;
        TEST_ASSERT_TRUE(driver.takeLinkEvent(ev));
        TEST_ASSERT_EQUAL(CameraLinkEvent::Connected, ev);
        liveOp = CameraOp();
        (void)written(now + 2, &liveOp);
        CameraTelemetry t;
        while (driver.takeTelemetry(t))
        {
        }
    }
};

void connect_posts_the_dial_and_the_up_begins_the_handshake()
{
    Rig r;
    r.driver.connect(r.record, 100, /*wakeFirst=*/false);
    TEST_ASSERT_EQUAL(CameraLinkState::Connecting, r.driver.linkState());
    r.dialled();
    r.driver.update(200);
    CameraOp op;
    TEST_ASSERT_TRUE(r.take(op));
    TEST_ASSERT_EQUAL(CameraOp::Kind::Write, op.kind);
    TEST_ASSERT_EQUAL_UINT8(GoProDriver::Command, op.channel);
    uint8_t frame[4];
    const uint8_t n = goproBuildGetHardwareInfo(frame, sizeof frame);
    TEST_ASSERT_EQUAL_UINT8(n, op.len);
    TEST_ASSERT_EQUAL_MEMORY(frame, op.frame, n);
    // Up is the transport alone: Connected waits for the register response.
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
}

// A model number with no row is held as unlisted; a listed one is not.
void an_unlisted_model_number_is_held_as_unlisted()
{
    for (uint8_t v = 1; v < kCameraModelRows; v++)
    {
        const CameraModel m = static_cast<CameraModel>(v);
        if (cameraModelFacts(m).protocol == CameraProtocol::OpenGoPro)
        {
            Rig listed(true, m);
            listed.live(1000);
            TEST_ASSERT_FALSE(listed.driver.heldModelUnlisted());
        }
    }
    Rig r;
    r.named(100, 0x4a);
    TEST_ASSERT_EQUAL(CameraModel::Unknown, r.driver.heldModel());
    TEST_ASSERT_TRUE(r.driver.heldModelUnlisted());
}

void the_register_response_completes_the_connect()
{
    Rig r;
    r.driver.connect(r.record, 100, /*wakeFirst=*/false);
    r.dialled();
    r.driver.update(200);
    (void)r.written(200);
    r.notify(GoProDriver::CommandRsp, kHardwareInfoOk, sizeof kHardwareInfoOk);
    r.driver.update(201);
    CameraOp op;
    TEST_ASSERT_EQUAL_UINT8(1, r.written(201, &op));
    TEST_ASSERT_EQUAL_UINT8(GoProDriver::Query, op.channel);
    TEST_ASSERT_EQUAL_UINT8(0x53, op.frame[1]); // Register for Status Updates
    TEST_ASSERT_EQUAL(CameraModel::GoPro, r.driver.heldModel());
    r.notify(GoProDriver::QueryRsp, kRegisterRsp, sizeof kRegisterRsp);
    r.driver.update(202);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Connected, ev);
    CameraTelemetry t;
    TEST_ASSERT_TRUE(r.driver.takeTelemetry(t));
    TEST_ASSERT_EQUAL(CameraTelemetry::Field::Recording, t.field);
    TEST_ASSERT_EQUAL_UINT32(1, t.value);
}

void a_record_press_is_acked_by_the_shutter_response()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendRecord(RecordDecision::Start, 2000));
    TEST_ASSERT_TRUE(r.driver.commandPending());
    CameraOp op;
    TEST_ASSERT_EQUAL_UINT8(1, r.written(2000, &op));
    TEST_ASSERT_EQUAL(CameraOp::Kind::Record, op.kind);
    uint8_t frame[8];
    const uint8_t n = goproBuildSetShutter(true, frame, sizeof frame);
    TEST_ASSERT_EQUAL_MEMORY(frame, op.frame, n);
    r.notify(GoProDriver::CommandRsp, kShutterAck, sizeof kShutterAck);
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOn, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);
    TEST_ASSERT_FALSE(r.driver.commandPending());
}

void an_unanswered_command_fails_after_the_timeout()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendRecord(RecordDecision::Start, 2000));
    (void)r.written(2000);
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_FALSE(r.driver.takeCommandOutcome(which, out));
    r.driver.update(4000);
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Failed, out);
    TEST_ASSERT_EQUAL_UINT16(1, r.driver.diag().unansweredFailed);
    TEST_ASSERT_EQUAL_UINT8(0x01, r.driver.diag().lastRefusalId);
}

void a_handshake_that_never_finishes_drops_the_link()
{
    Rig r;
    r.driver.connect(r.record, 100, /*wakeFirst=*/false);
    r.dialled();
    r.driver.update(200);
    (void)r.written(200);
    r.driver.update(200 + CameraTruth::kLostMs);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Lost, ev);
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, r.driver.linkState());
    TEST_ASSERT_EQUAL_UINT8(0x3C, r.driver.diag().lastRefusalId);
    CameraOp op;
    bool disconnected = false;
    while (r.take(op))
    {
        disconnected = disconnected || op.kind == CameraOp::Kind::Disconnect;
    }
    TEST_ASSERT_TRUE(disconnected);
}

void burst_before_its_preset_is_known_is_refused_and_video_loads_its_group()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_FALSE(r.driver.sendMode(CameraMode::Burst, 2000));
    TEST_ASSERT_FALSE(r.driver.commandPending());
    TEST_ASSERT_TRUE(r.driver.sendMode(CameraMode::Video, 2000));
    CameraOp op;
    TEST_ASSERT_EQUAL_UINT8(1, r.written(2000, &op));
    TEST_ASSERT_EQUAL(CameraOp::Kind::ChangeMode, op.kind);
    uint8_t frame[8];
    const uint8_t n = goproBuildLoadPresetGroup(kGoProPresetGroupVideo, frame, sizeof frame);
    TEST_ASSERT_EQUAL_MEMORY(frame, op.frame, n);
}

void a_refused_group_is_a_refused_mode()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendMode(CameraMode::Video, 2000));
    (void)r.written(2000);
    r.notify(GoProDriver::CommandRsp, kGroupRefused, sizeof kGroupRefused);
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::Mode, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Refused, out);
    TEST_ASSERT_EQUAL_UINT16(1, r.driver.diag().refusedFailed);
}

void a_hero12_asks_for_its_presets_at_live()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.askedPresets());
}

void a_mission_names_its_model_and_asks_for_no_presets()
{
    Rig r(true, CameraModel::Mission1Pro);
    r.live(1000);
    TEST_ASSERT_EQUAL(CameraModel::Mission1Pro, r.driver.heldModel());
    TEST_ASSERT_FALSE(r.askedPresets());
}

// The Photo group goes out on the command channel, then the sub mode on the
// settings channel once the group is acked, carrying the flat mode asked for.
void missionModeUpTo(Rig &r, CameraMode mode, uint32_t flat, uint32_t at)
{
    TEST_ASSERT_TRUE(r.driver.sendMode(mode, at));
    CameraOp op;
    TEST_ASSERT_EQUAL_UINT8(1, r.written(at, &op));
    uint8_t frame[8];
    uint8_t n = goproBuildLoadPresetGroup(kGoProPresetGroupPhoto, frame, sizeof frame);
    TEST_ASSERT_EQUAL_MEMORY(frame, op.frame, n);
    r.notify(GoProDriver::CommandRsp, kGroupAck, sizeof kGroupAck);
    r.driver.update(at + 1);
    TEST_ASSERT_EQUAL_UINT8(1, r.written(at + 1, &op));
    TEST_ASSERT_EQUAL_UINT8(GoProDriver::Settings, op.channel);
    n = goproBuildSetSubMode((uint8_t)flat, frame, sizeof frame);
    TEST_ASSERT_EQUAL_UINT8(n, op.len);
    TEST_ASSERT_EQUAL_MEMORY(frame, op.frame, n);
}

void a_mission_burst_is_its_sub_mode_and_the_flat_mode_settles_it()
{
    Rig r(true, CameraModel::Mission1Pro);
    r.live(1000);
    missionModeUpTo(r, CameraMode::Burst, kGoProFlatPhotoBurst, 2000);

    CameraCommand which;
    CameraCommandOutcome out;
    // The group's own push is Photo: not yet the mode asked for.
    r.notify(GoProDriver::QueryRsp, kMissionFlatPhoto, sizeof kMissionFlatPhoto);
    r.driver.update(2002);
    TEST_ASSERT_FALSE(r.driver.takeCommandOutcome(which, out));
    r.notify(GoProDriver::QueryRsp, kMissionFlatBurst, sizeof kMissionFlatBurst);
    r.driver.update(2003);
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::Mode, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);
}

void a_mission_photo_is_settled_by_the_groups_own_push()
{
    Rig r(true, CameraModel::Mission1Pro);
    r.live(1000);
    missionModeUpTo(r, CameraMode::Photo, kGoProFlatPhotoSingle, 2000);
    r.notify(GoProDriver::QueryRsp, kMissionFlatPhoto, sizeof kMissionFlatPhoto);
    r.driver.update(2002);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);
}

void a_mission_sub_mode_never_reached_fails_at_the_timeout()
{
    Rig r(true, CameraModel::Mission1Pro);
    r.live(1000);
    missionModeUpTo(r, CameraMode::Burst, kGoProFlatPhotoBurst, 2000);
    r.notify(GoProDriver::QueryRsp, kMissionFlatPhoto, sizeof kMissionFlatPhoto);
    r.driver.update(2002);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_FALSE(r.driver.takeCommandOutcome(which, out));
    r.driver.update(4100);
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Failed, out);
    // A late Burst after the timeout settles nothing.
    r.notify(GoProDriver::QueryRsp, kMissionFlatBurst, sizeof kMissionFlatBurst);
    r.driver.update(4101);
    TEST_ASSERT_FALSE(r.driver.takeCommandOutcome(which, out));
}

void a_mission_video_is_its_group_alone()
{
    Rig r(true, CameraModel::Mission1Pro);
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendMode(CameraMode::Video, 2000));
    (void)r.written(2000);
    r.notify(GoProDriver::CommandRsp, kGroupAck, sizeof kGroupAck);
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);
    TEST_ASSERT_EQUAL_UINT8(0, r.written(2001));
}

void nothing_is_posted_before_the_worker_runs()
{
    Rig r(/*attached=*/false);
    r.driver.connect(r.record, 100, /*wakeFirst=*/false);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Failed, ev);
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, r.driver.linkState());
    CameraOp op;
    TEST_ASSERT_FALSE(r.take(op));
}
} // namespace

int main()
{
    UNITY_BEGIN();
    RUN_TEST(connect_posts_the_dial_and_the_up_begins_the_handshake);
    RUN_TEST(an_unlisted_model_number_is_held_as_unlisted);
    RUN_TEST(the_register_response_completes_the_connect);
    RUN_TEST(a_record_press_is_acked_by_the_shutter_response);
    RUN_TEST(an_unanswered_command_fails_after_the_timeout);
    RUN_TEST(a_handshake_that_never_finishes_drops_the_link);
    RUN_TEST(burst_before_its_preset_is_known_is_refused_and_video_loads_its_group);
    RUN_TEST(a_refused_group_is_a_refused_mode);
    RUN_TEST(a_hero12_asks_for_its_presets_at_live);
    RUN_TEST(a_mission_names_its_model_and_asks_for_no_presets);
    RUN_TEST(a_mission_burst_is_its_sub_mode_and_the_flat_mode_settles_it);
    RUN_TEST(a_mission_photo_is_settled_by_the_groups_own_push);
    RUN_TEST(a_mission_sub_mode_never_reached_fails_at_the_timeout);
    RUN_TEST(a_mission_video_is_its_group_alone);
    RUN_TEST(nothing_is_posted_before_the_worker_runs);
    return UNITY_END();
}
