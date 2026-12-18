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
const uint32_t kBoundMs = 500;
uint32_t now = 1000;

ConfigRuntime runtime;

void pass()
{
    now += kPassMs;
    cameraStackUpdate(now, false, false);
    cameraStackSettle(now);
}

} // namespace

void setUp() {}
void tearDown() {}

static void a_stop_the_radio_refuses_is_reported()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    const PairSet paired = onePairedGoPro();
    const PairRecord &r = paired.records[0];
    TEST_ASSERT_TRUE(seedInService(paired, ConfigDefaults::make(paired)));
    TEST_ASSERT_TRUE(keys.add(r.bond, r.bondLen));
    runtime.load();
    cameraStackRadioWhenNeeded(1, 1);
    cameraStackBegin(runtime);

    radio.stopsInTime = false;
    TEST_ASSERT_FALSE(cameraStackStop(kBoundMs));
    TEST_ASSERT_EQUAL_UINT8(1, radio.stops);
    TEST_ASSERT_EQUAL_UINT32(kBoundMs, radio.stopBoundMs);
}

static void a_refused_stop_leaves_the_pass_running()
{
    const uint16_t published = radio.publishes;
    pass();
    TEST_ASSERT_EQUAL_UINT16(published + 1, radio.publishes);
    TEST_ASSERT_EQUAL_UINT8(0, radio.begins);

    radio.quiet = false;
    TEST_ASSERT_FALSE(cameraStackQuiet());
    radio.quiet = true;
}

static void a_stop_in_time_is_reported()
{
    radio.stopsInTime = true;
    TEST_ASSERT_TRUE(cameraStackStop(kBoundMs));
    TEST_ASSERT_EQUAL_UINT8(2, radio.stops);
}

static void a_pass_after_the_stop_reaches_no_radio()
{
    const uint16_t published = radio.publishes;
    BleBond bond;
    const PairRecord &r = onePairedGoPro().records[0];
    TEST_ASSERT_TRUE(BleBond::unpack(r.bond, r.bondLen, bond));
    TEST_ASSERT_TRUE(radio.hear(bond, now));
    pass();
    pass();
    TEST_ASSERT_EQUAL_UINT16(published, radio.publishes);
    TEST_ASSERT_EQUAL_UINT8(1, radio.waiting());
}

static void a_stopped_stack_is_quiet()
{
    radio.quiet = false;
    TEST_ASSERT_TRUE(cameraStackQuiet());
    radio.quiet = true;
}

static void a_stopped_stack_reconciles_no_bonds()
{
    radio.begun = true;
    TEST_ASSERT_FALSE(cameraStackReconcileBonds());
    radio.begun = false;
}

static void a_stopped_stack_refuses_discovery_and_a_bind()
{
    BleBond bond;
    TEST_ASSERT_EQUAL((int)SetupRefusal::Busy, (int)cameraStartDiscovery(now));
    TEST_ASSERT_EQUAL((int)SetupRefusal::Busy, (int)cameraPair(bond, now));
    TEST_ASSERT_EQUAL_UINT8(0, radio.begins);
}

static void a_radio_stopped_before_it_began_never_begins()
{
    TEST_ASSERT_EQUAL_UINT8(1, cameraSet().count());

    pass();
    pass();
    TEST_ASSERT_EQUAL_UINT8(0, radio.begins);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_stop_the_radio_refuses_is_reported);
    RUN_TEST(a_refused_stop_leaves_the_pass_running);
    RUN_TEST(a_stop_in_time_is_reported);
    RUN_TEST(a_pass_after_the_stop_reaches_no_radio);
    RUN_TEST(a_stopped_stack_is_quiet);
    RUN_TEST(a_stopped_stack_reconciles_no_bonds);
    RUN_TEST(a_stopped_stack_refuses_discovery_and_a_bind);
    RUN_TEST(a_radio_stopped_before_it_began_never_begins);
    return UNITY_END();
}
