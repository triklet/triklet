#include <unity.h>

#include "CameraLink.h"
#include "CameraTask.h"

namespace
{
void connecting(CameraLink &link)
{
    link.begin();
    link.connecting();
    link.dial(link.attempt());
}

void live(CameraLink &link)
{
    connecting(link);
    TEST_ASSERT_TRUE(link.adopt());
    link.complete();
    link.pump();
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(link.takeEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Connected, ev);
}

} // namespace

void setUp() {}
void tearDown() {}

void a_link_up_reads_connected_and_raises_nothing_until_the_session_completes()
{
    CameraLink link;
    connecting(link);
    TEST_ASSERT_TRUE(link.adopt());
    link.pump();
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, link.state());
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(link.takeEvent(ev));
    TEST_ASSERT_FALSE(link.startCommand(CameraCommand::ShutterOn));
}

void an_attempt_overtaken_by_disconnect_is_neither_adopted_nor_heard()
{
    CameraLink link;
    connecting(link);
    link.disconnect();
    TEST_ASSERT_TRUE(link.dialOvertaken());
    TEST_ASSERT_FALSE(link.adopt());
    link.dialFailed();
    link.pump();
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(link.takeEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, link.state());
}

void a_link_overtaken_after_adoption_is_held_until_released_and_its_loss_is_dropped()
{
    CameraLink link;
    connecting(link);
    TEST_ASSERT_TRUE(link.adopt());
    TEST_ASSERT_TRUE(link.held());
    link.disconnect();
    TEST_ASSERT_TRUE(link.held());
    link.drop(CameraLinkEvent::Lost);
    TEST_ASSERT_FALSE(link.held());
    link.pump();
    CameraLinkEvent ev;
    TEST_ASSERT_FALSE(link.takeEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, link.state());
}

void one_command_at_a_time_until_its_outcome_arrives()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::ShutterOn));
    TEST_ASSERT_FALSE(link.startCommand(CameraCommand::Mode));
    link.sent(CameraCommand::ShutterOn, 100);
    link.settle(CameraCommandOutcome::Acked);
    link.pump();
    TEST_ASSERT_FALSE(link.commandPending());
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(link.takeOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOn, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Acked, out);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::Mode));
}

void an_outcome_from_before_a_disconnect_is_dropped()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::Mode));
    link.sent(CameraCommand::Mode, 100);
    link.disconnect();
    TEST_ASSERT_FALSE(link.commandPending());
    link.settle(CameraCommandOutcome::Acked);
    link.pump();
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_FALSE(link.takeOutcome(which, out));
}

void a_lost_link_fails_its_command_before_it_reports_the_loss()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::ShutterOff));
    link.sent(CameraCommand::ShutterOff, 100);
    link.settle(CameraCommandOutcome::Failed);
    link.drop(CameraLinkEvent::Lost);
    link.pump();
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(link.takeOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Failed, out);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(link.takeEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Lost, ev);
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, link.state());
    TEST_ASSERT_FALSE(link.startCommand(CameraCommand::ShutterOn));
}

void a_command_is_overdue_from_its_write_not_from_its_post()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_FALSE(link.overdue(5000, 2000));
    link.sent(CameraCommand::ShutterOn, 1000);
    TEST_ASSERT_FALSE(link.overdue(2999, 2000));
    TEST_ASSERT_TRUE(link.overdue(3000, 2000));
}

void a_post_that_never_left_fails_at_once()
{
    CameraLink link;
    live(link);
    TEST_ASSERT_TRUE(link.startCommand(CameraCommand::Mode));
    link.commandNotSent();
    TEST_ASSERT_FALSE(link.commandPending());
    CameraCommand which;
    CameraCommandOutcome out;
    TEST_ASSERT_TRUE(link.takeOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::Mode, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Failed, out);

    link.disconnect();
    link.connecting();
    link.connectNotSent();
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(link.takeEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Failed, ev);
    TEST_ASSERT_EQUAL(CameraLinkState::Idle, link.state());
}

void a_refusal_raised_on_a_held_link_leaves_it_held()
{
    CameraLink link;
    live(link);
    link.raise(CameraLinkEvent::Failed);
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(link.takeEvent(ev));
    TEST_ASSERT_EQUAL(CameraLinkEvent::Failed, ev);
    TEST_ASSERT_EQUAL(CameraLinkState::Connected, link.state());
}

void telemetry_comes_out_in_the_order_pushed()
{
    CameraLink link;
    link.begin();
    link.pushTelemetry(CameraTelemetry::Field::BatteryPercent, 80, 0);
    link.pushTelemetry(CameraTelemetry::Field::RecordingSeconds, 12, 1);
    CameraTelemetry t;
    TEST_ASSERT_TRUE(link.takeTelemetry(t));
    TEST_ASSERT_EQUAL_UINT32(80, t.value);
    TEST_ASSERT_TRUE(link.takeTelemetry(t));
    TEST_ASSERT_EQUAL_UINT32(12, t.value);
    TEST_ASSERT_EQUAL_UINT8(1, t.source);
    TEST_ASSERT_FALSE(link.takeTelemetry(t));
}

void telemetry_left_by_a_link_the_loop_gave_up_is_not_read_as_the_next_ones()
{
    CameraLink link;
    live(link);
    link.pushTelemetry(CameraTelemetry::Field::Recording, 1, 0);
    link.disconnect();
    link.connecting();
    link.dial(link.attempt());
    TEST_ASSERT_TRUE(link.adopt());
    link.pump();
    link.pushTelemetry(CameraTelemetry::Field::Recording, 0, 0);
    CameraTelemetry t;
    TEST_ASSERT_TRUE(link.takeTelemetry(t));
    TEST_ASSERT_EQUAL_UINT32(0, t.value);
    TEST_ASSERT_FALSE(link.takeTelemetry(t));
}

void telemetry_left_by_a_link_the_camera_task_dropped_is_discarded()
{
    CameraLink link;
    live(link);
    link.pushTelemetry(CameraTelemetry::Field::BatteryPercent, 80, 0);
    link.drop(CameraLinkEvent::Lost);
    link.pump();
    CameraTelemetry t;
    TEST_ASSERT_FALSE(link.takeTelemetry(t));
}

void a_report_the_loop_had_no_room_for_is_counted()
{
    CameraLink link;
    connecting(link);
    for (size_t i = 0; i <= CameraLink::kReports; i++)
    {
        link.dialFailed();
    }
    TEST_ASSERT_EQUAL_UINT32(1, link.reportsLost());
}

void a_write_answers_for_the_command_its_op_carries()
{
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOn, commandOf(CameraOp::record(RecordDecision::Start)));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOn, commandOf(CameraOp::record(RecordDecision::Still)));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOff, commandOf(CameraOp::record(RecordDecision::Stop)));
    TEST_ASSERT_EQUAL(CameraCommand::None, commandOf(CameraOp::record(RecordDecision::None)));
    TEST_ASSERT_EQUAL(CameraCommand::Mode, commandOf(CameraOp::changeMode(CameraMode::Burst)));
    TEST_ASSERT_EQUAL(CameraCommand::None, commandOf(CameraOp::disconnect()));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_link_up_reads_connected_and_raises_nothing_until_the_session_completes);
    RUN_TEST(an_attempt_overtaken_by_disconnect_is_neither_adopted_nor_heard);
    RUN_TEST(a_link_overtaken_after_adoption_is_held_until_released_and_its_loss_is_dropped);
    RUN_TEST(one_command_at_a_time_until_its_outcome_arrives);
    RUN_TEST(an_outcome_from_before_a_disconnect_is_dropped);
    RUN_TEST(a_lost_link_fails_its_command_before_it_reports_the_loss);
    RUN_TEST(a_command_is_overdue_from_its_write_not_from_its_post);
    RUN_TEST(a_post_that_never_left_fails_at_once);
    RUN_TEST(a_refusal_raised_on_a_held_link_leaves_it_held);
    RUN_TEST(telemetry_comes_out_in_the_order_pushed);
    RUN_TEST(telemetry_left_by_a_link_the_loop_gave_up_is_not_read_as_the_next_ones);
    RUN_TEST(telemetry_left_by_a_link_the_camera_task_dropped_is_discarded);
    RUN_TEST(a_report_the_loop_had_no_room_for_is_counted);
    RUN_TEST(a_write_answers_for_the_command_its_op_carries);
    return UNITY_END();
}
