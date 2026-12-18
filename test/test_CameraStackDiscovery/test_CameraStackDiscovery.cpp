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
const int kRunLevel = 2;
const int kSetupLevel = 7;
uint32_t now = 1000;

ConfigRuntime runtime;

void setupPass()
{
    now += kPassMs;
    cameraStackUpdate(now, true, false);
    cameraStackSettle(now);
}

} // namespace

void setUp() {}
void tearDown() {}

static void with_nothing_paired_the_radio_waits_through_setup()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    PairSet none;
    TEST_ASSERT_TRUE(seedInService(none, ConfigDefaults::make(none)));
    runtime.load();
    cameraStackRadioWhenNeeded(kRunLevel, kSetupLevel);
    cameraStackBegin(runtime);
    TEST_ASSERT_FALSE(cameraFunctionGated());

    setupPass();
    setupPass();
    TEST_ASSERT_EQUAL_UINT8(0, radio.begins);
}

static void discovery_begins_the_radio_and_opens()
{
    TEST_ASSERT_EQUAL((int)SetupRefusal::None, (int)cameraStartDiscovery(now));

    TEST_ASSERT_EQUAL_UINT8(1, radio.begins);
    TEST_ASSERT_TRUE(radio.driversAddedAtBegin);
    TEST_ASSERT_EQUAL_INT(kRunLevel, radio.runLevel);
    TEST_ASSERT_EQUAL_INT(kSetupLevel, radio.setupLevel);
}

static void a_second_discovery_does_not_begin_it_again()
{
    cameraCloseDiscovery();
    setupPass();
    TEST_ASSERT_EQUAL((int)SetupRefusal::None, (int)cameraStartDiscovery(now));
    TEST_ASSERT_EQUAL_UINT8(1, radio.begins);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(with_nothing_paired_the_radio_waits_through_setup);
    RUN_TEST(discovery_begins_the_radio_and_opens);
    RUN_TEST(a_second_discovery_does_not_begin_it_again);
    return UNITY_END();
}
