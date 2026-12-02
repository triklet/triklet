// A turn runs its command before it steps every session, so a write goes out
// before the step that reports on it.

#include <unity.h>

#include "CameraTask.h"

namespace
{

struct OrderSession : BleSession
{
    char log[4] = {};
    uint8_t count = 0;

    void note(char c)
    {
        TEST_ASSERT_LESS_THAN_UINT8(sizeof log - 1, count); // keeps log a string
        log[count++] = c;
    }

    void workerStep() override { note('s'); }
    void doConnect(const CameraOp &) override { note('c'); }
    void doDisconnect() override { note('d'); }
    void doRecord(const CameraOp &) override { note('r'); }
    void doChangeMode(const CameraOp &) override { note('m'); }
    bool dialOvertaken() const override { return false; }
};

} // namespace

void setUp() {}
void tearDown() {}

void a_write_runs_before_every_step_of_its_turn()
{
    OrderSession first;
    OrderSession second;
    BleSession *sessions[] = {&first, &second};
    CameraOps ops;
    ops.begin();
    CameraOp op = CameraOp::record(RecordDecision::Still);
    op.session = 1;
    TEST_ASSERT_TRUE(ops.send(op));
    cameraTaskTurn(ops, sessions, 2, 0);

    TEST_ASSERT_EQUAL_STRING("s", first.log);
    TEST_ASSERT_EQUAL_STRING("rs", second.log);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_write_runs_before_every_step_of_its_turn);
    return UNITY_END();
}
