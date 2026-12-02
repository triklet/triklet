// The session runs on the loop and the camera task writes its frames: what each
// write's report does to the command, and when the session starts over.

#include <unity.h>

#include "CameraLink.h"
#include "CameraTask.h"
#include "DumlProtocol.h"

namespace
{

// A link the camera task has reported up, whose session has completed.
void live(CameraLink &link)
{
    link.begin();
    link.connecting();
    link.dial(link.attempt());
    TEST_ASSERT_TRUE(link.adopt());
    link.pump();
    TEST_ASSERT_TRUE(link.takeUp());
    link.complete();
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(link.takeEvent(ev));
}

struct Heard
{
    uint8_t count = 0;
    bool ok = false;
};

void pumpInto(CameraLink &link, Heard &heard)
{
    link.pump([&heard](bool ok) {
        heard.count++;
        heard.ok = ok;
    });
}

struct WriteSession : BleSession
{
    uint8_t writes = 0;
    uint8_t tag = 0;

    void workerStep() override {}
    void doConnect(const CameraOp &) override {}
    void doDisconnect() override {}
    void doWrite(const CameraOp &op) override
    {
        writes++;
        tag = op.tag;
    }
    bool dialOvertaken() const override { return false; }
};

} // namespace

void setUp() {}
void tearDown() {}

void a_command_is_overdue_from_the_write_the_camera_task_reports()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::ShutterOn));
    link.pump();
    TEST_ASSERT_FALSE(link.overdue(9000, 2000));
    link.wrote(CameraCommand::ShutterOn, true, 1000);
    link.pump();
    TEST_ASSERT_FALSE(link.overdue(2999, 2000));
    TEST_ASSERT_TRUE(link.overdue(3000, 2000));
}

void a_command_keeps_the_clock_its_first_frame_set()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::Mode));
    link.wrote(CameraCommand::Mode, true, 1000);
    link.wrote(CameraCommand::Mode, true, 1500);
    link.pump();
    TEST_ASSERT_TRUE(link.overdue(3000, 2000));
}

void a_command_whose_frame_was_not_written_fails()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::Mode));
    link.wrote(CameraCommand::Mode, false, 1000);
    link.pump();
    TEST_ASSERT_FALSE(link.commandPending());
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(link.takeOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::Mode, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Failed, out);
}

void a_session_write_leaves_the_command_alone_and_reaches_the_session()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::ShutterOn));
    link.wrote(CameraCommand::None, false, 1000);
    Heard heard;
    pumpInto(link, heard);
    TEST_ASSERT_TRUE(link.commandPending());
    TEST_ASSERT_EQUAL_UINT8(1, heard.count);
    TEST_ASSERT_FALSE(heard.ok);
}

void a_write_for_a_link_since_given_up_is_not_heard()
{
    CameraLink link;
    live(link);
    link.wrote(CameraCommand::None, true, 1000);
    link.disconnect();
    Heard heard;
    pumpInto(link, heard);
    TEST_ASSERT_EQUAL_UINT8(0, heard.count);
}

void a_session_that_gives_its_link_up_fails_its_command_and_hears_nothing_after()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::ShutterOff));
    link.lose(CameraLinkEvent::Lost);
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, link.state());
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(link.takeOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Failed, out);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(link.takeEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Lost, ev);

    link.drop(CameraLinkEvent::Lost);
    link.pump();
    TEST_ASSERT_FALSE(link.takeEvent(ev));
}

void the_session_starts_over_each_time_the_link_comes_up()
{
    CameraLink link;
    live(link);
    link.pump();
    TEST_ASSERT_FALSE(link.takeUp());
    link.resubscribed();
    link.pump();
    TEST_ASSERT_TRUE(link.takeUp());
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, link.state());
    link.drop(CameraLinkEvent::Lost);
    link.resubscribed();
    link.pump();
    TEST_ASSERT_FALSE(link.takeUp());
}

void a_session_write_runs_on_its_session()
{
    WriteSession first;
    WriteSession second;
    BleSession *sessions[] = {&first, &second};
    CameraOps ops;
    ops.begin();
    CameraOp op = CameraOp::write();
    op.session = 1;
    op.tag = 0x2B;
    TEST_ASSERT_TRUE(ops.send(op));
    cameraTaskTurn(ops, sessions, 2, 0);
    TEST_ASSERT_EQUAL_UINT8(0, first.writes);
    TEST_ASSERT_EQUAL_UINT8(1, second.writes);
    TEST_ASSERT_EQUAL_HEX8(0x2B, second.tag);
    TEST_ASSERT_EQUAL(CameraCommand::None, commandOf(op));
}

void the_largest_frame_a_session_sends_fits_an_op()
{
    char identifier[kDumlIdentifierChars + 1];
    for (uint8_t i = 0; i < kDumlIdentifierChars; i++)
    {
        identifier[i] = 'a';
    }
    identifier[kDumlIdentifierChars] = '\0';
    uint8_t frame[64];
    uint16_t n = 0;
    TEST_ASSERT_TRUE(dumlBuildSetPairingPin(identifier, "osmo", 1, frame, sizeof frame, n));
    TEST_ASSERT_LESS_OR_EQUAL_UINT16(sizeof CameraOp().frame, n);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_command_is_overdue_from_the_write_the_camera_task_reports);
    RUN_TEST(a_command_keeps_the_clock_its_first_frame_set);
    RUN_TEST(a_command_whose_frame_was_not_written_fails);
    RUN_TEST(a_session_write_leaves_the_command_alone_and_reaches_the_session);
    RUN_TEST(a_write_for_a_link_since_given_up_is_not_heard);
    RUN_TEST(a_session_that_gives_its_link_up_fails_its_command_and_hears_nothing_after);
    RUN_TEST(the_session_starts_over_each_time_the_link_comes_up);
    RUN_TEST(a_session_write_runs_on_its_session);
    RUN_TEST(the_largest_frame_a_session_sends_fits_an_op);
    return UNITY_END();
}
