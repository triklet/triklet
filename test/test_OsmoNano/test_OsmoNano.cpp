#include <string.h>

#include <unity.h>

#include "DumlProtocol.h"
#include "NanoDriver.h"
#include "SessionRig.h"

void setUp() {}
void tearDown() {}

namespace
{
const uint8_t kAddr[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};

BleBond bondAt(uint8_t first)
{
    BleBond b;
    b.addr[0] = first;
    return b;
}

struct Rig : SessionRig<NanoDriver>
{
    explicit Rig(const uint8_t *addr = kAddr)
        : SessionRig(1, 2, CameraModel::OsmoNano, bondAt(0x22))
    {
        if (addr != nullptr)
        {
            driver.localAddress(addr);
        }
    }

    void frame(uint8_t cmdSet, uint8_t cmdId, uint8_t flags, const uint8_t *payload, uint8_t len, uint16_t seq = 7)
    {
        uint8_t out[128];
        uint16_t n = 0;
        TEST_ASSERT_TRUE(dumlBuild(cmdSet, cmdId, flags, seq, payload, len, kDumlSenderApp, out, sizeof out, n));
        DumlFrame f;
        TEST_ASSERT_EQUAL(DumlParseResult::ValidFrame, dumlParse(out, n, f));
        TEST_ASSERT_TRUE(NanoDriver::wanted(f));
        TEST_ASSERT_TRUE(driver.notifications().push(0, out, n));
    }

    static uint16_t sentSeq(const CameraOp &op)
    {
        DumlFrame f;
        TEST_ASSERT_EQUAL(DumlParseResult::ValidFrame, dumlParse(op.frame, op.len, f));
        return f.seq;
    }

    void asked(bool bind)
    {
        if (bind)
            driver.bind(record, 100);
        else
            driver.connect(record, 100, false);
        dialled();
        driver.update(200);
        (void)written(200);
        const uint8_t asking[] = {0x00, 0x02};
        frame(kDumlSetPairing, kDumlIdSetPairingPin, kDumlResponse, asking, sizeof asking);
        driver.update(201);
    }

    void live(uint32_t now)
    {
        driver.connect(record, now, false);
        dialled();
        driver.update(now);
        TEST_ASSERT_EQUAL_UINT8(3, written(now));
        const uint8_t known[] = {0x00, 0x01};
        frame(kDumlSetPairing, kDumlIdSetPairingPin, kDumlResponse, known, sizeof known);
        driver.update(now + 1);
        CameraLinkEvent ev;
        TEST_ASSERT_TRUE(driver.takeLinkEvent(ev));
        TEST_ASSERT_EQUAL(CameraLinkEvent::Connected, ev);
    }
};

void the_up_posts_the_three_opening_frames_in_order()
{
    Rig r;
    r.driver.connect(r.record, 100, false);
    r.dialled();
    r.driver.update(200);
    CameraOp op;
    const uint8_t ids[] = {kDumlIdSessionOpen, kDumlIdWake, kDumlIdSetPairingPin};
    for (uint8_t i = 0; i < 3; i++)
    {
        TEST_ASSERT_TRUE(r.take(op));
        TEST_ASSERT_EQUAL(CameraOp::Kind::Write, op.kind);
        TEST_ASSERT_EQUAL_UINT8(ids[i], op.tag);
    }
    TEST_ASSERT_FALSE(r.take(op));
    char id[kDumlIdentifierChars + 1];
    TEST_ASSERT_TRUE(dumlBridgeIdentifier(kAddr, id, sizeof id));
    TEST_ASSERT_EQUAL_STRING(id, r.driver.pairingIdentifier());
    uint8_t frame[64];
    uint16_t n = 0;
    TEST_ASSERT_TRUE(dumlBuildSetPairingPin(id, NanoDriver::kPairingToken, 3, frame, sizeof frame, n));
    TEST_ASSERT_EQUAL_UINT8(n, op.len);
    TEST_ASSERT_EQUAL_MEMORY(frame, op.frame, n);
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
}

void without_the_board_address_the_session_refuses_to_register()
{
    Rig r(nullptr);
    r.driver.connect(r.record, 100, false);
    r.dialled();
    r.driver.update(200);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Failed, ev);
    TEST_ASSERT_EQUAL_STRING("", r.driver.pairingIdentifier());
}

void already_paired_completes_the_connect()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, r.driver.linkState());
    TEST_ASSERT_FALSE(r.driver.awaitingApproval());
}

void approval_required_in_a_bind_waits_for_the_owner_then_acknowledges()
{
    Rig r;
    r.asked(true);
    TEST_ASSERT_TRUE(r.driver.awaitingApproval());
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
    r.driver.update(5000);
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
    const uint8_t approved[] = {kDumlPairingApproved};
    r.frame(kDumlSetPairing, kDumlIdPairingApproval, kDumlRequest, approved, sizeof approved);
    r.driver.update(5001);
    CameraOp op;
    TEST_ASSERT_EQUAL_UINT8(1, r.written(5001, &op));
    TEST_ASSERT_EQUAL_UINT8(kDumlIdPairingApproval, op.tag);
    r.driver.update(5002);
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Connected, ev);
    TEST_ASSERT_FALSE(r.driver.awaitingApproval());
}

void a_rejection_on_the_camera_fails_the_bind_unacknowledged()
{
    Rig r;
    r.asked(true);
    TEST_ASSERT_TRUE(r.driver.awaitingApproval());
    const uint8_t rejected[] = {0x00};
    r.frame(kDumlSetPairing, kDumlIdPairingApproval, kDumlRequest, rejected, sizeof rejected);
    r.driver.update(1000);
    TEST_ASSERT_EQUAL_UINT8(0, r.written(1000));
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Failed, ev);
    TEST_ASSERT_FALSE(r.driver.awaitingApproval());
    TEST_ASSERT_EQUAL_UINT16(1, r.driver.diag().refusedFailed);
    TEST_ASSERT_EQUAL_UINT8(kDumlIdPairingApproval, r.driver.diag().lastRefusalId);
}

void approval_required_on_a_reconnect_is_a_lost_link()
{
    Rig r;
    r.asked(false);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Lost, ev);
    TEST_ASSERT_EQUAL_UINT16(1, r.driver.diag().refusedFailed);
    TEST_ASSERT_EQUAL_UINT8(kDumlIdSetPairingPin, r.driver.diag().lastRefusalId);
}

void the_registration_times_out()
{
    Rig r;
    r.driver.connect(r.record, 100, false);
    r.dialled();
    r.driver.update(200);
    (void)r.written(200);
    r.driver.update(2199);
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(r.driver.takeLinkEvent(ev));
    r.driver.update(2200);
    TEST_ASSERT_TRUE(r.driver.takeLinkEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Lost, ev);
    TEST_ASSERT_EQUAL_UINT16(1, r.driver.diag().unansweredFailed);
}

void the_status_frame_reports_the_recording_and_the_capacity()
{
    Rig r;
    r.live(1000);
    uint8_t status[58] = {};
    status[0] = kDumlStateRecording;
    status[29] = 12;
    status[17] = 0x93;
    status[18] = 0x0D;
    status[57] = kDumlModeVideo;
    r.frame(kDumlSetCamera, kDumlIdCamStatus, kDumlResponse, status, sizeof status);
    r.driver.update(1001);
    CameraTelemetry t;
    TEST_ASSERT_TRUE(r.driver.takeTelemetry(t));
    TEST_ASSERT_EQUAL(CameraTelemetry::Field::Recording, t.field);
    TEST_ASSERT_EQUAL_UINT32(1, t.value);
    TEST_ASSERT_EQUAL_UINT8(NanoDriver::SrcStatus, t.source);
    TEST_ASSERT_TRUE(r.driver.takeTelemetry(t));
    TEST_ASSERT_EQUAL(CameraTelemetry::Field::RecordingSeconds, t.field);
    TEST_ASSERT_EQUAL_UINT32(12, t.value);
    TEST_ASSERT_TRUE(r.driver.takeTelemetry(t));
    TEST_ASSERT_EQUAL(CameraTelemetry::Field::RemainingPhotos, t.field);
    TEST_ASSERT_EQUAL_UINT32(0, t.value);
    TEST_ASSERT_TRUE(r.driver.takeTelemetry(t));
    TEST_ASSERT_EQUAL(CameraTelemetry::Field::RemainingVideoSeconds, t.field);
    TEST_ASSERT_EQUAL_UINT32(3475, t.value);
    TEST_ASSERT_TRUE(r.driver.takeTelemetry(t));
    TEST_ASSERT_EQUAL(CameraTelemetry::Field::Mode, t.field);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)CameraMode::Video, t.value);
    TEST_ASSERT_FALSE(r.driver.takeTelemetry(t));
}

void a_still_is_its_own_frame_and_its_answer_settles_it()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendRecord(RecordDecision::Still, 2000));
    CameraOp op;
    TEST_ASSERT_EQUAL_UINT8(1, r.written(2000, &op));
    TEST_ASSERT_EQUAL(CameraOp::Kind::Record, op.kind);
    TEST_ASSERT_EQUAL_UINT8(kDumlIdShootPhoto, op.tag);
    uint8_t frame[32];
    uint16_t n = 0;
    TEST_ASSERT_TRUE(dumlBuildShootPhoto(4, frame, sizeof frame, n));
    TEST_ASSERT_EQUAL_UINT8(n, op.len);
    TEST_ASSERT_EQUAL_MEMORY(frame, op.frame, n);
    const uint8_t ok[] = {0x00};
    r.frame(kDumlSetCamera, kDumlIdShootPhoto, kDumlResponse, ok, sizeof ok, Rig::sentSeq(op));
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOn, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);
}

void a_request_on_a_sent_id_does_not_answer_the_command()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendRecord(RecordDecision::Start, 2000));
    (void)r.written(2000);
    const uint8_t ok[] = {0x00};
    r.frame(kDumlSetCamera, kDumlIdRecord, kDumlRequest, ok, sizeof ok);
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_FALSE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_TRUE(r.driver.commandPending());
}

void an_answer_at_another_seq_does_not_settle_the_command()
{
    Rig r;
    r.live(1000);
    TEST_ASSERT_TRUE(r.driver.sendRecord(RecordDecision::Start, 2000));
    CameraOp op;
    TEST_ASSERT_EQUAL_UINT8(1, r.written(2000, &op));
    const uint16_t seq = Rig::sentSeq(op);
    const uint8_t ok[] = {0x00};
    r.frame(kDumlSetCamera, kDumlIdRecord, kDumlResponse, ok, sizeof ok, seq - 1);
    r.driver.update(2001);
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_FALSE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_TRUE(r.driver.commandPending());
    r.frame(kDumlSetCamera, kDumlIdRecord, kDumlResponse, ok, sizeof ok, seq);
    r.driver.update(2002);
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOn, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);
}
} // namespace

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_up_posts_the_three_opening_frames_in_order);
    RUN_TEST(without_the_board_address_the_session_refuses_to_register);
    RUN_TEST(already_paired_completes_the_connect);
    RUN_TEST(approval_required_in_a_bind_waits_for_the_owner_then_acknowledges);
    RUN_TEST(a_rejection_on_the_camera_fails_the_bind_unacknowledged);
    RUN_TEST(approval_required_on_a_reconnect_is_a_lost_link);
    RUN_TEST(the_registration_times_out);
    RUN_TEST(the_status_frame_reports_the_recording_and_the_capacity);
    RUN_TEST(a_still_is_its_own_frame_and_its_answer_settles_it);
    RUN_TEST(a_request_on_a_sent_id_does_not_answer_the_command);
    RUN_TEST(an_answer_at_another_seq_does_not_settle_the_command);
    return UNITY_END();
}
