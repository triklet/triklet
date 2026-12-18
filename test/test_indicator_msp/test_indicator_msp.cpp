#include <unity.h>

#include "Diagnostics.h"
#include "Indicator.h"

void setUp() {}
void tearDown() {}

namespace
{

const Condition kAllConditions[] = {
    Condition::FcNeverDetected,
    Condition::FcStoppedAnswering,
    Condition::FcUnsupportedVariant,
    Condition::FcUnsupportedVersion,
    Condition::OsdUnavailable,
    Condition::NoRcData,
    Condition::NoCameraDetectable,
    Condition::ActiveCameraOffline,
    Condition::CameraModelUnsupported,
    Condition::PairingIntegrity,
    Condition::CameraFunctionOff,
    Condition::ConfigReset,
    Condition::PairingLost,
    Condition::StorageDegraded,
    Condition::SetupServiceFailed,
    Condition::InternalFault,
};

static_assert(sizeof(kAllConditions) / sizeof(kAllConditions[0]) == kConditionCount,
              "kAllConditions no longer lists every Condition");

bool isMspSilence(Condition c)
{
    return c == Condition::FcNeverDetected || c == Condition::FcStoppedAnswering;
}

IndicatorRendering runRendering(const Diagnostics &d, bool setupEntryEligible)
{
    return indicatorRenderingFor(d.internalFault(), false, d.mspSilent(), setupEntryEligible);
}

} // namespace

static void each_msp_silence_is_degraded_in_the_window_and_after_it()
{
    const IndicatorRendering fault{IndicatorState::RunFault, false};
    const Condition silences[] = {Condition::FcNeverDetected, Condition::FcStoppedAnswering};
    for (Condition c : silences)
    {
        Diagnostics d;
        d.raise(c, CapabilityState::Failed);
        TEST_ASSERT_TRUE(d.mspSilent());
        TEST_ASSERT_TRUE(runRendering(d, true) == fault);
        TEST_ASSERT_TRUE(runRendering(d, false) == fault);
    }
}

static void every_other_condition_leaves_run_normal()
{
    const IndicatorRendering windowBlink{IndicatorState::RunNormal, true};
    const IndicatorRendering solid{IndicatorState::RunNormal, false};
    for (Condition c : kAllConditions)
    {
        if (isMspSilence(c) || c == Condition::InternalFault)
        {
            continue;
        }
        Diagnostics d;
        d.raise(c, CapabilityState::Failed);
        TEST_ASSERT_FALSE(d.mspSilent());
        TEST_ASSERT_TRUE(runRendering(d, true) == windowBlink);
        TEST_ASSERT_TRUE(runRendering(d, false) == solid);
    }
}

static void no_rc_data_asks_the_page_for_attention_and_not_the_led()
{
    Diagnostics d;
    d.raise(Condition::NoRcData, CapabilityState::Failed);
    TEST_ASSERT_TRUE(d.attentionRequired());
    TEST_ASSERT_TRUE(runRendering(d, false) == (IndicatorRendering{IndicatorState::RunNormal, false}));
}

static void an_internal_fault_still_outranks_everything()
{
    Diagnostics d;
    d.raise(Condition::InternalFault, CapabilityState::Failed);
    TEST_ASSERT_FALSE(d.mspSilent());
    TEST_ASSERT_EQUAL(IndicatorState::InternalFault, runRendering(d, true).state);
    TEST_ASSERT_EQUAL(IndicatorState::InternalFault, runRendering(d, false).state);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(each_msp_silence_is_degraded_in_the_window_and_after_it);
    RUN_TEST(every_other_condition_leaves_run_normal);
    RUN_TEST(no_rc_data_asks_the_page_for_attention_and_not_the_led);
    RUN_TEST(an_internal_fault_still_outranks_everything);
    return UNITY_END();
}
