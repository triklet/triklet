// The lazy camera start's status scan as the seventh BLE radio policy: where it
// is derived, what it asks of the radio, and that nothing changes while it is
// not asked for.

#include <unity.h>

#include "BleRadio.h"
#include "CameraScan.h"
#include "NullDriver.h"

void setUp() {}
void tearDown() {}

namespace
{

struct StubDriver : NullDriver
{
    CameraProtocol protocol() const override { return CameraProtocol::OpenGoPro; }
};

struct Rig
{
    Rig()
        : scan(drivers)
    {
        drivers.add(driver);
    }

    StubDriver driver;
    CameraDrivers drivers;
    CameraScan scan;
};

} // namespace

void the_status_scan_is_an_active_whitelisted_scan_at_thirty_percent()
{
    TEST_ASSERT_TRUE(policyScans(BlePolicy::StatusScan));
    TEST_ASSERT_TRUE(policyActive(BlePolicy::StatusScan));
    TEST_ASSERT_TRUE(policyWhitelists(BlePolicy::StatusScan));
    TEST_ASSERT_EQUAL_UINT16(30, policyWindowMs(BlePolicy::StatusScan));
}

void the_other_policies_keep_their_shape()
{
    TEST_ASSERT_TRUE(policyWhitelists(BlePolicy::RunListen));
    TEST_ASSERT_FALSE(policyWhitelists(BlePolicy::Run));
    TEST_ASSERT_FALSE(policyWhitelists(BlePolicy::SetupNormal));
    TEST_ASSERT_FALSE(policyWhitelists(BlePolicy::SetupDiscovery));
    TEST_ASSERT_FALSE(policyActive(BlePolicy::Run));
    TEST_ASSERT_FALSE(policyActive(BlePolicy::SetupNormal));
}

void in_run_the_status_scan_replaces_the_idle_run_policy()
{
    Rig r;
    r.scan.setStatusScan(true);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::StatusScan);
    // RUN_LISTEN, inside the window, outranks it (they never overlap in the pass).
    r.scan.setListeningForReadiness(true);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::RunListen);
    r.scan.setListeningForReadiness(false);
    r.scan.setStatusScan(false);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::Run);
}

void in_setup_it_yields_to_a_bind_and_returns()
{
    Rig r;
    r.scan.enterSetup();
    r.scan.setStatusScan(true);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::StatusScan);
    r.scan.beginPairing();
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupPairing);
    TEST_ASSERT_FALSE(r.scan.want().runs);
    r.scan.endPairing();
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::StatusScan);
    r.scan.setStatusScan(false);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupNormal);
}

void in_setup_it_yields_to_discovery_for_its_dwell()
{
    Rig r;
    r.scan.enterSetup();
    r.scan.setStatusScan(true);
    CameraRecord none[kCameraSlots];
    TEST_ASSERT_TRUE(r.scan.startDiscovery(none, kCameraSlots, 1000));
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupDiscovery);
    r.scan.closeDiscovery();
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::StatusScan);
}

void it_runs_with_the_window_closed()
{
    // Active, so the closed window's "nothing to hear" does not silence it.
    Rig r;
    r.scan.setNothingToHear(true);
    r.scan.setStatusScan(true);
    TEST_ASSERT_TRUE(r.scan.want().runs);
    r.scan.enterSetup();
    TEST_ASSERT_TRUE(r.scan.want().runs);
}

void discovery_is_refused_in_run_under_the_status_scan()
{
    Rig r;
    r.scan.setStatusScan(true);
    CameraRecord none[kCameraSlots];
    TEST_ASSERT_FALSE(r.scan.startDiscovery(none, kCameraSlots, 1000));
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::StatusScan);
}

void the_scan_record_says_the_mode_apart_from_the_policy()
{
    // SETUP's transmit level follows the mode: the status scan in RUN must not
    // raise it, and in SETUP must not miss it.
    Rig r;
    r.scan.setStatusScan(true);
    TEST_ASSERT_FALSE(r.scan.want().setup);
    r.scan.enterSetup();
    TEST_ASSERT_TRUE(r.scan.want().setup);
    TEST_ASSERT_TRUE(r.scan.want().policy == BlePolicy::StatusScan);
}

void with_the_preference_off_setup_and_policy_agree_as_before()
{
    // Off, the mode bit equals policySetup(policy) on every path, so the
    // transmit level moves exactly where it did.
    Rig r;
    TEST_ASSERT_EQUAL(policySetup(r.scan.want().policy), r.scan.want().setup);
    r.scan.setListeningForReadiness(true);
    TEST_ASSERT_EQUAL(policySetup(r.scan.want().policy), r.scan.want().setup);
    r.scan.setListeningForReadiness(false);
    r.scan.enterSetup();
    TEST_ASSERT_EQUAL(policySetup(r.scan.want().policy), r.scan.want().setup);
    r.scan.beginPairing();
    TEST_ASSERT_EQUAL(policySetup(r.scan.want().policy), r.scan.want().setup);
}

void a_change_of_mode_changes_the_scan_record()
{
    Rig r;
    r.scan.setStatusScan(true);
    const BleScan run = r.scan.want();
    r.scan.enterSetup();
    TEST_ASSERT_FALSE(run == r.scan.want());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_status_scan_is_an_active_whitelisted_scan_at_thirty_percent);
    RUN_TEST(the_other_policies_keep_their_shape);
    RUN_TEST(in_run_the_status_scan_replaces_the_idle_run_policy);
    RUN_TEST(in_setup_it_yields_to_a_bind_and_returns);
    RUN_TEST(in_setup_it_yields_to_discovery_for_its_dwell);
    RUN_TEST(it_runs_with_the_window_closed);
    RUN_TEST(discovery_is_refused_in_run_under_the_status_scan);
    RUN_TEST(the_scan_record_says_the_mode_apart_from_the_policy);
    RUN_TEST(with_the_preference_off_setup_and_policy_agree_as_before);
    RUN_TEST(a_change_of_mode_changes_the_scan_record);
    return UNITY_END();
}
