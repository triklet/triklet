#include <stdint.h>

#include <unity.h>

#include "CameraProfile.h"
#include "GoProDriver.h"
#include "SessionRig.h"

void setUp() {}
void tearDown() {}

namespace
{
const uint8_t kHardwareInfoOk[] = {0x04, 0x3C, 0x00, 0x01, 0x3E};
const uint8_t kRegisterRsp[] = {0x05, 0x53, 0x00, 0x0A, 0x01, 0x01};

BleBond bondAt(uint8_t first)
{
    BleBond b;
    b.addr[0] = first;
    b.type = 1;
    return b;
}

struct Rig : SessionRig<GoProDriver>
{
    Rig()
        : SessionRig(0, 1, CameraModel::GoPro, bondAt(0x11)) {}

    void live(uint32_t now)
    {
        driver.connect(record, now, false);
        dialled();
        driver.update(now);
        TEST_ASSERT_EQUAL_UINT8(1, written(now));
        TEST_ASSERT_TRUE(driver.notifications().push(GoProDriver::CommandRsp, kHardwareInfoOk, sizeof kHardwareInfoOk));
        driver.update(now + 1);
        TEST_ASSERT_EQUAL_UINT8(1, written(now + 1));
        TEST_ASSERT_TRUE(driver.notifications().push(GoProDriver::QueryRsp, kRegisterRsp, sizeof kRegisterRsp));
        driver.update(now + 2);
        CameraLinkEvent ev;
        TEST_ASSERT_TRUE(driver.takeLinkEvent(ev));
        TEST_ASSERT_EQUAL(CameraLinkEvent::Connected, ev);
        (void)written(now + 2);
    }
};

void an_unanswered_command_fails_at_the_timeout_and_not_a_millisecond_before()
{
    Rig r;
    r.live(1000);

    const uint32_t wroteAt = 2000;
    TEST_ASSERT_TRUE(r.driver.sendRecord(RecordDecision::Start, wroteAt));
    TEST_ASSERT_EQUAL_UINT8(1, r.written(wroteAt));

    CameraCommand which;
    CameraCommandOutcome out;
    r.driver.update(wroteAt + CameraSession::kCommandTimeoutMs - 1);
    TEST_ASSERT_FALSE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_TRUE(r.driver.commandPending());

    r.driver.update(wroteAt + CameraSession::kCommandTimeoutMs);
    TEST_ASSERT_TRUE(r.driver.takeCommandOutcome(which, out));
    TEST_ASSERT_EQUAL(CameraCommand::ShutterOn, which);
    TEST_ASSERT_EQUAL(CameraCommandOutcome::Failed, out);
    TEST_ASSERT_FALSE(r.driver.commandPending());
    TEST_ASSERT_EQUAL_UINT16(1, r.driver.diag().unansweredFailed);
}

} // namespace

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(an_unanswered_command_fails_at_the_timeout_and_not_a_millisecond_before);
    return UNITY_END();
}
