// Record and mode writes ride the camera task's queue with connect and
// disconnect, so the order the loop posts is the order the camera sees.

#include <unity.h>

#include "CameraTask.h"

namespace
{

struct RecordingSession : BleSession
{
    CameraOp seen[4];
    uint8_t count = 0;

    void note(const CameraOp &op)
    {
        TEST_ASSERT_LESS_THAN_UINT8(sizeof seen / sizeof seen[0], count);
        seen[count++] = op;
    }

    void workerStep() override {}
    void doConnect(const CameraOp &op) override { note(op); }
    void doDisconnect() override { note(CameraOp::disconnect()); }
    void doRecord(const CameraOp &op) override { note(op); }
    void doChangeMode(const CameraOp &op) override { note(op); }
    bool dialOvertaken() const override { return false; }
};

} // namespace

void setUp() {}
void tearDown() {}

void a_write_reaches_the_camera_before_a_later_disconnect()
{
    RecordingSession gopro;
    BleSession *sessions[] = {&gopro};
    CameraOps ops;
    ops.begin();
    TEST_ASSERT_TRUE(ops.send(CameraOp::record(RecordDecision::Start)));
    TEST_ASSERT_TRUE(ops.send(CameraOp::changeMode(CameraMode::Burst)));
    TEST_ASSERT_TRUE(ops.send(CameraOp::disconnect()));
    for (int i = 0; i < 3; i++)
    {
        cameraTaskTurn(ops, sessions, 1, 0);
    }

    TEST_ASSERT_EQUAL_UINT8(3, gopro.count);
    TEST_ASSERT_TRUE(gopro.seen[0].kind == CameraOp::Kind::Record);
    TEST_ASSERT_TRUE(gopro.seen[0].decision == RecordDecision::Start);
    TEST_ASSERT_TRUE(gopro.seen[1].kind == CameraOp::Kind::ChangeMode);
    TEST_ASSERT_TRUE(gopro.seen[1].mode == CameraMode::Burst);
    TEST_ASSERT_TRUE(gopro.seen[2].kind == CameraOp::Kind::Disconnect);
}

void a_write_runs_on_its_session()
{
    RecordingSession first;
    RecordingSession second;
    BleSession *sessions[] = {&first, &second};
    CameraOps ops;
    ops.begin();
    CameraOp op = CameraOp::record(RecordDecision::Stop);
    op.session = 1;
    TEST_ASSERT_TRUE(ops.send(op));
    cameraTaskTurn(ops, sessions, 2, 0);

    TEST_ASSERT_EQUAL_UINT8(0, first.count);
    TEST_ASSERT_EQUAL_UINT8(1, second.count);
    TEST_ASSERT_TRUE(second.seen[0].kind == CameraOp::Kind::Record);
    TEST_ASSERT_TRUE(second.seen[0].decision == RecordDecision::Stop);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_write_reaches_the_camera_before_a_later_disconnect);
    RUN_TEST(a_write_runs_on_its_session);
    return UNITY_END();
}
