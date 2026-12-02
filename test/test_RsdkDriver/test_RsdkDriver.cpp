// RsdkDriver's session on the loop, with the camera task played by the rig and
// the camera's frames built with the codec and queued as the transport queues
// them.
#include <string.h>

#include <unity.h>

#include "RsdkDriver.h"
#include "SessionRig.h"

void setUp() {}
void tearDown() {}

namespace
{
const uint8_t kAddr[6] = {0x96, 0x8e, 0x84, 0x72, 0xda, 0x90};
const uint32_t kAction6 = 0xFF55;

BleBond bondAt(uint8_t first)
{
    BleBond b;
    b.addr[0] = first;
    return b;
}

struct Rig : SessionRig<RsdkDriver>
{
    explicit Rig(const uint8_t *addr = kAddr)
        : SessionRig(2, 3, CameraModel::OsmoAction6, bondAt(0x33))
    {
        if (addr != nullptr)
        {
            driver.localAddress(addr);
        }
    }

    void frame(uint8_t type, uint16_t seq, uint8_t cmdSet, uint8_t cmdId, const uint8_t *payload, uint8_t len)
    {
        uint8_t out[128];
        uint16_t n = 0;
        TEST_ASSERT_TRUE(rsdkBuild(type, seq, cmdSet, cmdId, payload, len, out, sizeof out, n));
        RsdkFrame f;
        TEST_ASSERT_EQUAL(RsdkParseResult::ValidFrame, rsdkParse(out, n, f));
        TEST_ASSERT_TRUE(RsdkDriver::wanted(f));
        TEST_ASSERT_TRUE(driver.notifications().push(0, out, n));
    }

    // The camera's reply to a command: the record id, as the camera answers everything.
    void reply(uint16_t seq, uint8_t result)
    {
        frame(kRsdkTypeAck, seq, kRsdkSetCamera, kRsdkIdRecord, &result, 1);
    }

    void verdict(uint32_t cameraId, bool allowed, uint16_t seq = 0x00a3)
    {
        uint8_t p[33] = {0};
        memcpy(p, &cameraId, 4);
        p[26] = kRsdkVerifyVerdict;
        p[27] = allowed ? 0 : 1;
        frame(kRsdkTypeCommand, seq, kRsdkSetGeneral, kRsdkIdConnect, p, sizeof p);
    }

    void status(uint8_t mode, uint8_t state, uint16_t seconds, uint32_t photos, uint32_t left, uint8_t power,
                uint8_t battery)
    {
        uint8_t p[kRsdkStatusMin] = {0};
        p[0] = mode;
        p[1] = state;
        p[5] = (uint8_t)seconds;
        p[6] = (uint8_t)(seconds >> 8);
        memcpy(p + 19, &photos, 4);
        memcpy(p + 23, &left, 4);
        p[28] = power;
        p[37] = battery;
        frame(0x01, 0x5555, kRsdkSetCamera, kRsdkIdStatus, p, sizeof p);
    }

    // The request is out and written; the camera allows; the acknowledgement and the subscription leave.
    void allowed(uint32_t now, bool bind = false)
    {
        if (bind)
            driver.bind(record, now);
        else
            driver.connect(record, now, false);
        dialled();
        driver.update(now);
        TEST_ASSERT_EQUAL_UINT8(1, written(now));
        verdict(kAction6, true);
        driver.update(now + 1);
        CameraOp op;
        CameraOp ops[2];
        uint8_t n = 0;
        while (take(op))
        {
            TEST_ASSERT_TRUE(n < 2);
            ops[n++] = op;
            driver.link().wrote(commandOf(op), true, now + 1);
        }
        TEST_ASSERT_EQUAL_UINT8(2, n);
        TEST_ASSERT_EQUAL_UINT8(kRsdkIdConnect, ops[0].tag);
        TEST_ASSERT_EQUAL_UINT8(kRsdkIdSubscribe, ops[1].tag);
        RsdkFrame f;
        TEST_ASSERT_EQUAL(RsdkParseResult::ValidFrame, rsdkParse(ops[0].frame, ops[0].len, f));
        TEST_ASSERT_TRUE(f.response());
        TEST_ASSERT_EQUAL_UINT16(0x00a3, f.seq); // on the camera's sequence number
        TEST_ASSERT_EQUAL(RsdkParseResult::ValidFrame, rsdkParse(ops[1].frame, ops[1].len, f));
        subscribeSeq = f.seq;
    }

    void live(uint32_t now)
    {
        allowed(now);
        const uint8_t five[5] = {0};
        frame(kRsdkTypeAck, subscribeSeq, kRsdkSetCamera, kRsdkIdSubscribe, five, sizeof five);
        driver.update(now + 2);
        CameraLinkEvent ev;
        TEST_ASSERT_TRUE(driver.takeLinkEvent(ev));
        TEST_ASSERT_EQUAL(CameraLinkEvent::Connected, ev);
    }

    // The frame a command left as, parsed.
    RsdkFrame sent(uint32_t at, CameraOp::Kind kind, uint8_t tag)
    {
        CameraOp op;
        TEST_ASSERT_EQUAL_UINT8(1, written(at, &op));
        TEST_ASSERT_EQUAL(kind, op.kind);
        TEST_ASSERT_EQUAL_UINT8(tag, op.tag);
        memcpy(last, op.frame, op.len);
        RsdkFrame f;
        TEST_ASSERT_EQUAL(RsdkParseResult::ValidFrame, rsdkParse(last, op.len, f));
        return f;
    }

    uint16_t subscribeSeq = 0;
    uint8_t last[kCameraFrameMax];
};

void the_up_posts_the_connection_request_under_the_boards_identity()
{
    Rig r;
    r.driver.connect(r.record, 100, /*wakeFirst=*/false);
    r.dialled();
    r.driver.update(200);
    RsdkFrame f = r.sent(200, CameraOp::Kind::Write, kRsdkIdConnect);
    TEST_ASSERT_EQUAL_HEX8(kRsdkSetGeneral, f.cmdSet);
    TEST_ASSERT_EQUAL_UINT16(1, f.seq);
    uint32_t id = 0;
    memcpy(&id, f.payload, 4);
    TEST_ASSERT_EQUAL_HEX32(rsdkBridgeDeviceId(kAddr), id);
    TEST_ASSERT_EQUAL_HEX32(r.driver.deviceId(), id);
    const uint8_t printed[7] = {0x06, 0x90, 0xda, 0x72, 0x84, 0x8e, 0x96};
    TEST_ASSERT_EQUAL_MEMORY(printed, f.payload + 4, sizeof printed);
    TEST_ASSERT_EQUAL_UINT8(kRsdkVerifyNone, f.payload[26]); // a reconnect asks for no prompt
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_FALSE(r.driver.awaitingApproval());
}

void a_bind_asks_the_camera_to_prompt_and_waits_for_the_owner()
{
    Rig r;
    r.driver.bind(r.record, 100);
    r.dialled();
    r.driver.update(200);
    RsdkFrame f = r.sent(200, CameraOp::Kind::Write, kRsdkIdConnect);
    TEST_ASSERT_EQUAL_UINT8(kRsdkVerifyPrompt, f.payload[26]);
    TEST_ASSERT_TRUE(r.driver.awaitingApproval());
    // No deadline while a person is being waited for; the immediate reply changes nothing.
    r.driver.update(9000);
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
    const uint8_t okReply[9] = {0x55, 0xff, 0, 0, 0, 0, 0, 0, 0};
    r.frame(kRsdkTypeAck, 1, kRsdkSetGeneral, kRsdkIdConnect, okReply, sizeof okReply);
    r.driver.update(9001);
    TEST_ASSERT_TRUE(r.driver.awaitingApproval());
    TEST_ASSERT_EQUAL(CameraModel::OsmoAction6, r.driver.heldModel());
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
}

void without_the_board_address_the_session_refuses_to_open()
{
    Rig r(/*addr=*/nullptr);
    r.driver.connect(r.record, 100, /*wakeFirst=*/false);
    r.dialled();
    r.driver.update(200);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Failed, ev);
}

void the_verdict_is_acknowledged_and_the_subscriptions_reply_completes_the_connect()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, r.driver.linkState());
    TEST_ASSERT_FALSE(r.driver.awaitingApproval());
    TEST_ASSERT_EQUAL(CameraModel::OsmoAction6, r.driver.heldModel());
    TEST_ASSERT_FALSE(r.driver.heldModelUnlisted());
}

void a_bind_rejected_by_the_owner_fails()
{
    Rig r;
    r.driver.bind(r.record, 100);
    r.dialled();
    r.driver.update(200);
    (void)r.written(200);
    r.verdict(kAction6, false);
    r.driver.update(201);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Failed, ev);
    TEST_ASSERT_EQUAL_UINT16(1, r.driver.diag().refusedFailed);
    TEST_ASSERT_EQUAL_UINT8(kRsdkIdConnect, r.driver.diag().lastRefusalId);
}

void a_reconnect_rejected_is_a_lost_link()
{
    Rig r;
    r.driver.connect(r.record, 100, /*wakeFirst=*/false);
    r.dialled();
    r.driver.update(200);
    (void)r.written(200);
    r.verdict(kAction6, false);
    r.driver.update(201);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Lost, ev);
}

void a_reconnect_unanswered_times_out()
{
    Rig r;
    r.driver.connect(r.record, 100, /*wakeFirst=*/false);
    r.dialled();
    r.driver.update(200);
    (void)r.written(200);
    r.driver.update(3199);
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
    r.driver.update(3200);
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Lost, ev);
    TEST_ASSERT_EQUAL_UINT16(1, r.driver.diag().unansweredFailed);
    TEST_ASSERT_EQUAL_UINT8(kRsdkIdConnect, r.driver.diag().lastRefusalId);
}

void an_unanswered_subscription_times_out()
{
    Rig r;
    r.allowed(1000);
    r.driver.update(4000);
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
    r.driver.update(4001);
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Lost, ev);
    TEST_ASSERT_EQUAL_UINT8(kRsdkIdSubscribe, r.driver.diag().lastRefusalId);
}

// A camera naming a model this release has no row for is held unlisted.
void an_unlisted_device_id_is_held_as_unlisted()
{
    Rig r;
    r.driver.bind(r.record, 100);
    r.dialled();
    r.driver.update(200);
    (void)r.written(200);
    r.verdict(0xFF33, true);
    r.driver.update(201);
    TEST_ASSERT_EQUAL(CameraModel::Unknown, r.driver.heldModel());
    TEST_ASSERT_TRUE(r.driver.heldModelUnlisted());
}

void take(Rig &r, CameraTelemetry::Field field, uint32_t value)
{
    CameraTelemetry t;
    TEST_ASSERT_TRUE(r.driver.takeTelemetry(t));
    TEST_ASSERT_EQUAL(field, t.field);
    TEST_ASSERT_EQUAL_UINT32(value, t.value);
}

void the_status_push_reports_the_recording_the_capacity_and_the_battery()
{
    Rig r;
    r.live(1000);
    r.status(kRsdkModeVideo, kRsdkStatusShooting, 12, 0, 7303, 0, 90);
    r.driver.update(1001);
    take(r, CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    take(r, CameraTelemetry::Field::Recording, 1);
    take(r, CameraTelemetry::Field::RecordingSeconds, 12);
    take(r, CameraTelemetry::Field::RemainingPhotos, 0);
    take(r, CameraTelemetry::Field::RemainingVideoSeconds, 7303);
    take(r, CameraTelemetry::Field::BatteryPercent, 90);
    CameraTelemetry t;
    TEST_ASSERT_FALSE(r.driver.takeTelemetry(t));
}

// "Shooting" for the seconds after a still is not a recording, and a battery byte that is not a percentage is withheld.
void shooting_in_photo_is_not_a_recording()
{
    Rig r;
    r.live(1000);
    r.status(kRsdkModePhoto, kRsdkStatusShooting, 0, 33062, 0, 0, 200);
    r.driver.update(1001);
    take(r, CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    take(r, CameraTelemetry::Field::Recording, 0);
    take(r, CameraTelemetry::Field::RecordingSeconds, 0);
    take(r, CameraTelemetry::Field::RemainingPhotos, 33062);
    take(r, CameraTelemetry::Field::RemainingVideoSeconds, 0);
    CameraTelemetry t;
    TEST_ASSERT_FALSE(r.driver.takeTelemetry(t));
    r.status(0x0A, 0x01, 0, 0, 0, 0, 50);
    r.driver.update(1002);
    take(r, CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
}

void a_camera_that_falls_asleep_is_a_lost_link()
{
    Rig r;
    r.live(1000);
    r.status(kRsdkModeVideo, 0x01, 0, 0, 7303, kRsdkPowerAsleep, 89);
    r.driver.update(1001);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Lost, ev);
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, r.driver.linkState());
    CameraTelemetry t;
    TEST_ASSERT_FALSE(r.driver.takeTelemetry(t));
    CameraOp op;
    TEST_ASSERT_TRUE(r.take(op));
    TEST_ASSERT_EQUAL(CameraOp::Kind::Disconnect, op.kind);
}

void record_is_record_control_and_its_reply_settles_it_by_sequence_number()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendRecord(RecordDecision::Start, 2000));
    RsdkFrame f = r.sent(2000, CameraOp::Kind::Record, kRsdkIdRecord);
    uint8_t want[32];
    uint16_t n = 0;
    TEST_ASSERT_TRUE(rsdkBuildRecord(true, f.seq, want, sizeof want, n));
    TEST_ASSERT_EQUAL_MEMORY(want, r.last, n);
    // Another sequence number answers nothing; the command's own does.
    r.reply((uint16_t)(f.seq + 7), 0);
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_FALSE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_TRUE(r.driver.commandPending());
    r.reply(f.seq, 0);
    r.driver.update(2002);
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOn, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);

    TEST_ASSERT_TRUE(r.driver.sendRecord(RecordDecision::Stop, 3000));
    f = r.sent(3000, CameraOp::Kind::Record, kRsdkIdRecord);
    TEST_ASSERT_EQUAL_UINT8(0x01, f.payload[4]);
    r.reply(f.seq, 1);
    r.driver.update(3001);
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOff, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Refused, out);
    TEST_ASSERT_EQUAL_UINT16(1, r.driver.diag().refusedFailed);
}

void a_still_is_the_record_key()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendRecord(RecordDecision::Still, 2000));
    RsdkFrame f = r.sent(2000, CameraOp::Kind::Record, kRsdkIdKeyReport);
    TEST_ASSERT_EQUAL_HEX8(kRsdkSetGeneral, f.cmdSet);
    TEST_ASSERT_EQUAL_UINT8(kRsdkKeyRecord, f.payload[0]);
    r.reply(f.seq, 0);
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOn, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);
}

void a_mode_is_the_mode_switch_answered_under_the_record_id()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendMode(CameraMode::Photo, 2000));
    RsdkFrame f = r.sent(2000, CameraOp::Kind::ChangeMode, kRsdkIdSetMode);
    TEST_ASSERT_EQUAL_UINT8(kRsdkModePhoto, f.payload[4]);
    r.reply(f.seq, 0);
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::Mode, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);
    // Burst is not provided; Other is never a command.
    TEST_ASSERT_FALSE(r.driver.sendMode(CameraMode::Burst, 3000));
    TEST_ASSERT_FALSE(r.driver.commandPending());
    TEST_ASSERT_FALSE(r.driver.sendMode(CameraMode::Other, 3000));
}

void the_filter_keeps_replies_the_verdict_and_the_push_only()
{
    uint8_t out[64];
    uint16_t n = 0;
    RsdkFrame f;
    TEST_ASSERT_TRUE(rsdkBuild(0x00, 1, kRsdkSetCamera, 0x06, nullptr, 0, out, sizeof out, n));
    TEST_ASSERT_EQUAL(RsdkParseResult::ValidFrame, rsdkParse(out, n, f));
    TEST_ASSERT_FALSE(RsdkDriver::wanted(f)); // the mode-name push
    TEST_ASSERT_TRUE(rsdkBuild(kRsdkTypeAck, 1, kRsdkSetGeneral, 0x00, nullptr, 0, out, sizeof out, n));
    TEST_ASSERT_EQUAL(RsdkParseResult::ValidFrame, rsdkParse(out, n, f));
    TEST_ASSERT_TRUE(RsdkDriver::wanted(f)); // any reply
    TEST_ASSERT_TRUE(rsdkBuild(kRsdkTypeCommand, 1, kRsdkSetGeneral, kRsdkIdKeyReport, nullptr, 0, out, sizeof out, n));
    TEST_ASSERT_EQUAL(RsdkParseResult::ValidFrame, rsdkParse(out, n, f));
    TEST_ASSERT_FALSE(RsdkDriver::wanted(f));
}
} // namespace

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_up_posts_the_connection_request_under_the_boards_identity);
    RUN_TEST(a_bind_asks_the_camera_to_prompt_and_waits_for_the_owner);
    RUN_TEST(without_the_board_address_the_session_refuses_to_open);
    RUN_TEST(the_verdict_is_acknowledged_and_the_subscriptions_reply_completes_the_connect);
    RUN_TEST(a_bind_rejected_by_the_owner_fails);
    RUN_TEST(a_reconnect_rejected_is_a_lost_link);
    RUN_TEST(a_reconnect_unanswered_times_out);
    RUN_TEST(an_unanswered_subscription_times_out);
    RUN_TEST(an_unlisted_device_id_is_held_as_unlisted);
    RUN_TEST(the_status_push_reports_the_recording_the_capacity_and_the_battery);
    RUN_TEST(shooting_in_photo_is_not_a_recording);
    RUN_TEST(a_camera_that_falls_asleep_is_a_lost_link);
    RUN_TEST(record_is_record_control_and_its_reply_settles_it_by_sequence_number);
    RUN_TEST(a_still_is_the_record_key);
    RUN_TEST(a_mode_is_the_mode_switch_answered_under_the_record_id);
    RUN_TEST(the_filter_keeps_replies_the_verdict_and_the_push_only);
    return UNITY_END();
}
