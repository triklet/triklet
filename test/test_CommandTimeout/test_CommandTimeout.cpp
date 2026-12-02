// The command timeout at its edge, on a live GoPro session with the camera
// task played by the rig: a command the camera never answers is still pending
// one millisecond before the timeout and has failed at it.

#include <stdint.h>

#include <unity.h>

#include "CameraProfile.h"
#include "GoProDriver.h"
#include "SessionRig.h"

void setUp() {}
void tearDown() {}

namespace
{

// One general packet: [len][payload].
const uint8_t kHardwareInfoOk[] = {0x04, 0x3C, 0x00, 0x01, 0x3E};    // model 62, the HERO12 Black
const uint8_t kRegisterRsp[] = {0x05, 0x53, 0x00, 0x0A, 0x01, 0x01}; // encoding = 1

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

    // Connect, come up and answer the handshake: live, with nothing left to write.
    void live(uint32_t now)
    {
        driver.connect(record, now, /*wakeFirst=*/false);
        dialled();
        driver.update(now);
        TEST_ASSERT_EQUAL_UINT8(1, written(now)); // Get Hardware Info
        TEST_ASSERT_TRUE(driver.notifications().push(GoProDriver::CommandRsp, kHardwareInfoOk, sizeof kHardwareInfoOk));
        driver.update(now + 1);
        TEST_ASSERT_EQUAL_UINT8(1, written(now + 1)); // Register for Status Updates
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

    // The timeout runs from the write the camera task reports.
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
