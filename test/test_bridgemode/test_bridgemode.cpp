// BridgeMode's transitions: BOOT to RUN once, RUN to SETUP live (no restart),
// and nothing else without a restart.

#include <unity.h>

#include "BridgeMode.h"

void setUp() {}
void tearDown() {}

static void boot_enters_run_and_nothing_else()
{
    TEST_ASSERT_TRUE(bridgeModeMayEnter(BridgeMode::Boot, BridgeMode::Run));
    TEST_ASSERT_FALSE(bridgeModeMayEnter(BridgeMode::Boot, BridgeMode::Setup));
    TEST_ASSERT_FALSE(bridgeModeMayEnter(BridgeMode::Boot, BridgeMode::Boot));
}

static void run_enters_setup_live()
{
    TEST_ASSERT_TRUE(bridgeModeMayEnter(BridgeMode::Run, BridgeMode::Setup));
    TEST_ASSERT_FALSE(bridgeModeMayEnter(BridgeMode::Run, BridgeMode::Run));
    TEST_ASSERT_FALSE(bridgeModeMayEnter(BridgeMode::Run, BridgeMode::Boot));
}

static void setup_is_left_only_by_a_restart()
{
    TEST_ASSERT_FALSE(bridgeModeMayEnter(BridgeMode::Setup, BridgeMode::Run));
    TEST_ASSERT_FALSE(bridgeModeMayEnter(BridgeMode::Setup, BridgeMode::Boot));
    TEST_ASSERT_FALSE(bridgeModeMayEnter(BridgeMode::Setup, BridgeMode::Setup));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(boot_enters_run_and_nothing_else);
    RUN_TEST(run_enters_setup_live);
    RUN_TEST(setup_is_left_only_by_a_restart);
    return UNITY_END();
}
