// CameraStack: the camera objects' pass through its public functions, over the
// radio double and the memory stores. The stack is one set of objects per
// binary and latches its boot, so the cases run in main()'s order as one
// bridge's history: a boot with the camera function off, a boot with it on,
// RUN, an update, and Setup entry last, since nothing leaves Setup.

#include <unity.h>

#include "CameraDetails.h"
#include "CameraStack.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "FakeCameraRadio.h"
#include "MemoryBlobStore.h"
#include "NoDetails.h"
#include "ScriptedKeyStore.h"
#include "StoreSeed.h"

namespace
{

const uint32_t kPassMs = 10;
uint32_t now = 1000;

// The one paired camera: a GoPro in slot 1. No driver is registered, so it is
// heard and never dialled.
PairSet onePaired()
{
    PairSet s;
    PairRecord &r = s.records[0];
    r.slot = 1;
    r.model = CameraModel::GoPro;
    r.bondLen = kCameraBondBytes;
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
    {
        r.bond[i] = (uint8_t)(0xB0 + i);
    }
    return s;
}

BleBond pairedBond()
{
    const PairSet s = onePaired();
    BleBond b;
    BleBond::unpack(s.records[0].bond, s.records[0].bondLen, b);
    return b;
}

// A power-up with that camera paired: the stores seeded, loaded and handed to
// the stack. Each boot has its own runtime, which the stack keeps a pointer to.
void boot(bool cameraFunction)
{
    static ConfigRuntime off;
    static ConfigRuntime on;
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    const PairSet paired = onePaired();
    ConfigDocument doc = ConfigDefaults::make(paired);
    doc.bridge.cameraFunction = cameraFunction;
    TEST_ASSERT_TRUE(seedInService(paired, doc));
    TEST_ASSERT_TRUE(keys.add(paired.records[0].bond, paired.records[0].bondLen));
    ConfigRuntime &runtime = cameraFunction ? on : off;
    runtime.begin();
    cameraStackBegin(runtime);
}

void pass(bool setup = false, bool updating = false)
{
    now += kPassMs;
    cameraStackUpdate(now, setup, updating);
    cameraStackSettle(now);
}

DiagInputs diag()
{
    DiagInputs in;
    cameraDiagInputs(in);
    return in;
}

} // namespace

void setUp()
{
    radio = FakeCameraRadio();
}
void tearDown() {}

static void the_radio_begins_with_the_levels_after_its_drivers()
{
    cameraStackRadioBegin(3, 5);

    TEST_ASSERT_TRUE(radio.driversAddedAtBegin);
    TEST_ASSERT_EQUAL_UINT8(1, radio.begins);
    TEST_ASSERT_EQUAL_INT(3, radio.runLevel);
    TEST_ASSERT_EQUAL_INT(5, radio.setupLevel);
}

static void a_boot_with_the_camera_function_off_runs_nothing_past_the_gate()
{
    boot(false);
    TEST_ASSERT_TRUE(cameraFunctionGated());

    TEST_ASSERT_TRUE(radio.hear(pairedBond(), now + kPassMs));
    pass();

    // The advertisement is taken and a scan published, one that does not run.
    TEST_ASSERT_EQUAL_UINT8(0, radio.waiting());
    TEST_ASSERT_EQUAL_UINT16(1, radio.publishes);
    TEST_ASSERT_FALSE(radio.published.runs);

    const DiagInputs in = diag();
    TEST_ASSERT_TRUE(in.cameraFunctionOff);
    TEST_ASSERT_EQUAL_UINT8(1, in.pairedCameras);
    TEST_ASSERT_FALSE(in.anyCameraDetected);
    TEST_ASSERT_FALSE(in.availabilityCurrent);
    TEST_ASSERT_EQUAL((int)SetupRefusal::CameraFunctionOff, (int)cameraStartDiscovery(now));
}

static void adverts_drain_into_the_scan()
{
    boot(true);
    TEST_ASSERT_FALSE(cameraFunctionGated());

    // The first pass asks for the scan, filtered to the paired camera.
    pass();
    TEST_ASSERT_TRUE(radio.published.runs);
    TEST_ASSERT_TRUE(radio.published.watched.holds(pairedBond()));
    TEST_ASSERT_FALSE(diag().anyCameraDetected);

    // Heard inside the window, the camera is detected by the pass that took it.
    TEST_ASSERT_TRUE(radio.hear(pairedBond(), now + kPassMs));
    pass();
    TEST_ASSERT_EQUAL_UINT8(0, radio.waiting());
    TEST_ASSERT_TRUE(diag().anyCameraDetected);
    TEST_ASSERT_TRUE(diag().availabilityCurrent);
}

static void an_update_quiets_the_scan_and_the_stack_says_so()
{
    TEST_ASSERT_FALSE(cameraStackQuiet());

    pass(false, true);
    TEST_ASSERT_TRUE(cameraStackQuiet());
    // The pass's word alone is not enough: the worker must be idle too.
    radio.quiet = false;
    TEST_ASSERT_FALSE(cameraStackQuiet());
    radio.quiet = true;
    TEST_ASSERT_EQUAL((int)BlePolicy::SetupUpdate, (int)radio.published.policy);
    TEST_ASSERT_FALSE(radio.published.runs);
    TEST_ASSERT_TRUE(diag().bridgeHolds);
    TEST_ASSERT_FALSE(diag().availabilityCurrent);

    // The session given back, the scan resumes on that pass.
    pass();
    TEST_ASSERT_FALSE(cameraStackQuiet());
    TEST_ASSERT_TRUE(radio.published.runs);
    TEST_ASSERT_FALSE(diag().bridgeHolds);
}

static void the_internal_fault_follows_the_radio()
{
    radio.started = false;
    TEST_ASSERT_TRUE(diag().internalFault);

    radio.started = true;
    const DiagInputs in = diag();
    TEST_ASSERT_FALSE(in.internalFault);
    TEST_ASSERT_TRUE(in.cameraStack);
}

static void setup_entry_reaches_the_detail_store_once()
{
    TEST_ASSERT_EQUAL_UINT8(0, detailsEnteredSetup);

    pass(true);
    pass(true);
    TEST_ASSERT_EQUAL_UINT8(1, detailsEnteredSetup);
    TEST_ASSERT_TRUE(radio.published.setup);
    TEST_ASSERT_EQUAL((int)BlePolicy::SetupNormal, (int)radio.published.policy);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_radio_begins_with_the_levels_after_its_drivers);
    RUN_TEST(a_boot_with_the_camera_function_off_runs_nothing_past_the_gate);
    RUN_TEST(adverts_drain_into_the_scan);
    RUN_TEST(an_update_quiets_the_scan_and_the_stack_says_so);
    RUN_TEST(the_internal_fault_follows_the_radio);
    RUN_TEST(setup_entry_reaches_the_detail_store_once);
    return UNITY_END();
}
