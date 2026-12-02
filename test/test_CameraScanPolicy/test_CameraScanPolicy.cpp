// The BLE radio policy's scan as the camera pass hands it its facts: SETUP
// entry once, an update's quiet and the discovery it closes, the gate of the
// camera function turned off, the detection window, RUN_LISTEN and the lazy
// camera start's status scan.

#include <unity.h>

#include "CameraScan.h"

void setUp() {}
void tearDown() {}

namespace
{
struct Rig
{
    Rig()
        : scan(drivers)
    {
    }

    CameraDrivers drivers;
    CameraScan scan;
};

// A RUN boot with one camera, the window open and nothing else in force.
CameraScanFacts running()
{
    CameraScanFacts f;
    f.count = 1;
    return f;
}

void setup_is_entered_on_the_first_call_only()
{
    Rig r;
    TEST_ASSERT_TRUE(r.scan.enterSetup());
    TEST_ASSERT_FALSE(r.scan.enterSetup());
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupNormal);
}

void an_update_closes_an_open_discovery_and_holds_the_quiet()
{
    Rig r;
    CameraRecord set[1];
    r.scan.enterSetup();
    TEST_ASSERT_TRUE(r.scan.startDiscovery(set, 1, 0));
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupDiscovery);

    r.scan.setUpdating(true);
    TEST_ASSERT_TRUE(r.scan.updating());
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupUpdate);
    r.scan.setUpdating(true);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupUpdate);

    // A failed or cancelled update gives the session back; the discovery was
    // closed, not paused.
    r.scan.setUpdating(false);
    TEST_ASSERT_FALSE(r.scan.updating());
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupNormal);
}

void a_gated_boot_hears_nothing_and_asks_for_no_scan()
{
    Rig r;
    CameraScanFacts f = running();
    f.gated = true;
    f.lazy = true;
    f.wantsActiveReadiness = true;
    r.scan.setPass(f);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::Run);
    TEST_ASSERT_FALSE(r.scan.want().runs);

    f.windowOpen = false;
    r.scan.setPass(f);
    TEST_ASSERT_FALSE(r.scan.statusScanning());
    TEST_ASSERT_FALSE(r.scan.want().runs);
}

void there_is_something_to_hear_only_inside_the_window_over_a_set()
{
    Rig r;
    CameraScanFacts f = running();
    r.scan.setPass(f);
    TEST_ASSERT_TRUE(r.scan.want().runs);
    f.count = 0;
    r.scan.setPass(f);
    TEST_ASSERT_FALSE(r.scan.want().runs);
    f.count = 1;
    f.windowOpen = false;
    r.scan.setPass(f);
    TEST_ASSERT_FALSE(r.scan.want().runs);
}

void readiness_listening_follows_active_camera()
{
    Rig r;
    CameraScanFacts f = running();
    r.scan.setPass(f);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::Run);
    f.wantsActiveReadiness = true;
    r.scan.setPass(f);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::RunListen);
}

void the_status_scan_runs_after_the_window_with_the_lazy_start_over_a_set()
{
    Rig r;
    CameraScanFacts f = running();
    f.lazy = true;
    r.scan.setPass(f);
    TEST_ASSERT_FALSE(r.scan.statusScanning()); // the window is open, or not yet opened
    f.windowOpen = false;
    r.scan.setPass(f);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::StatusScan);
    TEST_ASSERT_TRUE(r.scan.want().runs);
    f.count = 0;
    r.scan.setPass(f);
    TEST_ASSERT_FALSE(r.scan.statusScanning());
    f.count = 1;
    f.lazy = false;
    r.scan.setPass(f);
    TEST_ASSERT_FALSE(r.scan.statusScanning());
}

} // namespace

int main()
{
    UNITY_BEGIN();
    RUN_TEST(setup_is_entered_on_the_first_call_only);
    RUN_TEST(an_update_closes_an_open_discovery_and_holds_the_quiet);
    RUN_TEST(a_gated_boot_hears_nothing_and_asks_for_no_scan);
    RUN_TEST(there_is_something_to_hear_only_inside_the_window_over_a_set);
    RUN_TEST(readiness_listening_follows_active_camera);
    RUN_TEST(the_status_scan_runs_after_the_window_with_the_lazy_start_over_a_set);
    return UNITY_END();
}
