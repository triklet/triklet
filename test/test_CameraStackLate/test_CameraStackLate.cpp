#include <unity.h>

#include "CameraStack.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "FakeCameraRadio.h"
#include "MemoryBlobStore.h"
#include "ScriptedKeyStore.h"
#include "StoreSeed.h"

namespace
{

const uint32_t kPassMs = 10;
const int kRunLevel = 3;
const int kSetupLevel = 5;
uint32_t now = 1000;

ConfigRuntime runtimeOff;
ConfigRuntime runtimeOn;

void boot(bool cameraFunction)
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    const PairSet paired = onePairedGoPro();
    ConfigDocument doc = ConfigDefaults::make(paired);
    doc.bridge.cameraFunction = cameraFunction;
    TEST_ASSERT_TRUE(seedInService(paired, doc));
    ConfigRuntime &runtime = cameraFunction ? runtimeOn : runtimeOff;
    runtime.load();
    cameraStackBegin(runtime);
}

void pass(bool setup = false)
{
    now += kPassMs;
    cameraStackUpdate(now, setup, false);
    cameraStackSettle(now);
}

bool slotOneUsable()
{
    const CameraRecord *r = cameraSet().bySlot(1);
    return r != nullptr && cameraSet().usable(*r);
}

} // namespace

void setUp() {}
void tearDown() {}

static void the_drivers_are_registered_and_the_radio_waits()
{
    cameraStackRadioWhenNeeded(kRunLevel, kSetupLevel);

    TEST_ASSERT_TRUE(radio.driversAdded);
    TEST_ASSERT_EQUAL_UINT8(0, radio.begins);
}

static void the_bond_store_is_closed_from_boot()
{
    TEST_ASSERT_FALSE(radio.storeWritesRefused);
    cameraStackStoreWritesOnlyInSetup();
    TEST_ASSERT_TRUE(radio.storeWritesRefused);
}

static void a_boot_with_the_camera_function_off_never_begins_it()
{
    boot(false);
    TEST_ASSERT_TRUE(cameraFunctionGated());
    TEST_ASSERT_EQUAL_UINT8(1, cameraSet().count());

    pass();
    pass();
    TEST_ASSERT_EQUAL_UINT8(0, radio.begins);

    TEST_ASSERT_EQUAL((int)SetupRefusal::CameraFunctionOff, (int)cameraStartDiscovery(now));
    TEST_ASSERT_EQUAL_UINT8(0, radio.begins);

    TEST_ASSERT_FALSE(cameraStackReconcileBonds());
    TEST_ASSERT_EQUAL_UINT16(0, keys.asked);
}

static void the_first_pass_with_a_paired_camera_begins_it()
{
    boot(true);
    TEST_ASSERT_FALSE(cameraFunctionGated());
    TEST_ASSERT_EQUAL_UINT8(0, radio.begins);
    TEST_ASSERT_EQUAL_UINT16(0, keys.asked);
    TEST_ASSERT_TRUE(slotOneUsable());

    pass();
    TEST_ASSERT_EQUAL_UINT8(1, radio.begins);
    TEST_ASSERT_TRUE(radio.storeWritesRefused);
    TEST_ASSERT_EQUAL_INT(kRunLevel, radio.runLevel);
    TEST_ASSERT_EQUAL_INT(kSetupLevel, radio.setupLevel);

    pass();
    TEST_ASSERT_EQUAL_UINT8(1, radio.begins);
}

static void a_lost_bond_is_marked_as_the_radio_begins()
{
    TEST_ASSERT_NOT_EQUAL_UINT16(0, keys.asked);
    TEST_ASSERT_FALSE(slotOneUsable());
    TEST_ASSERT_EQUAL_UINT8(1, runtimeOn.reconciliation().integrity);
}

static void the_bonds_reconcile_once_the_radio_is_up()
{
    const PairSet paired = onePairedGoPro();
    uint8_t orphan[kCameraBondBytes];
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
    {
        orphan[i] = (uint8_t)(0xE0 + i);
    }
    TEST_ASSERT_TRUE(keys.add(paired.records[0].bond, paired.records[0].bondLen));
    TEST_ASSERT_TRUE(keys.add(orphan, kCameraBondBytes));

    TEST_ASSERT_TRUE(cameraStackReconcileBonds());
    TEST_ASSERT_TRUE(slotOneUsable());
    TEST_ASSERT_EQUAL_UINT8(1, keys.bondCount());
    TEST_ASSERT_TRUE(keys.holds(paired.records[0].bond, paired.records[0].bondLen));
}

static void the_bond_store_opens_in_a_setup_pass()
{
    pass();
    TEST_ASSERT_TRUE(radio.storeWritesRefused);

    pass(true);
    TEST_ASSERT_FALSE(radio.storeWritesRefused);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_drivers_are_registered_and_the_radio_waits);
    RUN_TEST(the_bond_store_is_closed_from_boot);
    RUN_TEST(a_boot_with_the_camera_function_off_never_begins_it);
    RUN_TEST(the_first_pass_with_a_paired_camera_begins_it);
    RUN_TEST(a_lost_bond_is_marked_as_the_radio_begins);
    RUN_TEST(the_bonds_reconcile_once_the_radio_is_up);
    RUN_TEST(the_bond_store_opens_in_a_setup_pass);
    return UNITY_END();
}
