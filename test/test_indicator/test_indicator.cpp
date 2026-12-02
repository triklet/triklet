// The local status indicator: three user-visible states, an internal fault
// that looks like the degraded one, and Normal's two renderings -- the
// Setup-entry window blink at the gesture's cadence, and solid once it closes.

#include <unity.h>

#include "Indicator.h"

void setUp() {}
void tearDown() {}

// Two indicators asserted differently show the same pattern, phase for phase.
static void expectLockstep(Indicator &a, Indicator &b)
{
    for (uint32_t t = 0; t <= 3600; t += 50)
    {
        TEST_ASSERT_EQUAL_INT(a.update(t), b.update(t));
        TEST_ASSERT_EQUAL(a.level(), b.level());
    }
}

// Re-asserts the held rendering at 20 Hz, faster than the 10 Hz control poll,
// and reports whether the blink ever went dark. A restart on every assert
// would hold it solid on.
static bool everWentDarkUnderReassert(IndicatorRendering r)
{
    Indicator ind;
    ind.assertState(r);
    ind.update(0);

    bool everWentDark = false;
    for (uint32_t t = 0; t <= 2400; t += 50)
    {
        ind.assertState(r);
        ind.update(t);
        if (!ind.level())
        {
            everWentDark = true;
        }
    }
    return everWentDark;
}

static void run_normal_is_solid_on_and_green()
{
    Indicator ind;
    TEST_ASSERT_EQUAL(IndicatorState::RunNormal, ind.state());
    TEST_ASSERT_TRUE(ind.level());
    TEST_ASSERT_EQUAL(IndicatorColour::Green, ind.colour());

    TEST_ASSERT_EQUAL_INT(kIndicatorNever, ind.update(0));
    TEST_ASSERT_TRUE(ind.level());

    ind.update(10 * 60 * 1000);
    TEST_ASSERT_TRUE(ind.level());
}

static void run_fault_blinks_600_on_600_off_in_red()
{
    Indicator ind;
    ind.assertState({IndicatorState::RunFault, false});
    TEST_ASSERT_EQUAL(IndicatorColour::Red, ind.colour());

    TEST_ASSERT_EQUAL_INT(600, ind.update(0));
    TEST_ASSERT_TRUE(ind.level());

    TEST_ASSERT_EQUAL_INT(550, ind.update(50));
    TEST_ASSERT_TRUE(ind.level());

    TEST_ASSERT_EQUAL_INT(600, ind.update(600));
    TEST_ASSERT_FALSE(ind.level());

    TEST_ASSERT_EQUAL_INT(1, ind.update(1199));
    TEST_ASSERT_FALSE(ind.level());

    // 1200 ms is one full period.
    TEST_ASSERT_EQUAL_INT(600, ind.update(1200));
    TEST_ASSERT_TRUE(ind.level());
}

// Normal has two renderings and one meaning. While a pump could
// still count, Normal blinks in green -- the fault's pattern in the other
// colour, so whichever shows, the metronome is the gesture's.
static void run_normal_with_the_window_open_blinks_the_faults_cadence_in_green()
{
    Indicator normal, fault;
    normal.assertState({IndicatorState::RunNormal, true});
    fault.assertState({IndicatorState::RunFault, false});
    TEST_ASSERT_EQUAL(IndicatorState::RunNormal, normal.state());
    TEST_ASSERT_EQUAL(IndicatorColour::Green, normal.colour());
    TEST_ASSERT_EQUAL(IndicatorColour::Red, fault.colour());
    expectLockstep(fault, normal);
}

// The window's close is a pattern change and not a state change: Normal goes
// solid at once, mid-phase, and stays green.
static void the_window_closing_takes_normal_solid_at_once()
{
    Indicator ind;
    ind.assertState({IndicatorState::RunNormal, true});
    ind.update(0);
    ind.update(900);
    TEST_ASSERT_FALSE(ind.level());

    ind.assertState({IndicatorState::RunNormal, false});
    TEST_ASSERT_EQUAL(IndicatorState::RunNormal, ind.state());
    TEST_ASSERT_TRUE(ind.level());
    TEST_ASSERT_EQUAL(IndicatorColour::Green, ind.colour());
    TEST_ASSERT_EQUAL_INT(kIndicatorNever, ind.update(900));
    TEST_ASSERT_TRUE(ind.level());
}

// The window changes RunNormal's rendering and nothing else's: the derivation
// folds it away under every other state, so an edge there is the rendering
// already held and the pattern showing is not restarted.
static void the_window_is_folded_away_outside_run_normal()
{
    TEST_ASSERT_TRUE(indicatorRenderingFor(false, false, false, true).windowBlink);
    TEST_ASSERT_FALSE(indicatorRenderingFor(false, false, false, false).windowBlink);

    TEST_ASSERT_TRUE(indicatorRenderingFor(false, false, true, true) ==
                     indicatorRenderingFor(false, false, true, false)); // RunFault
    TEST_ASSERT_TRUE(indicatorRenderingFor(false, true, false, true) ==
                     indicatorRenderingFor(false, true, false, false)); // Setup
    TEST_ASSERT_TRUE(indicatorRenderingFor(true, false, false, true) ==
                     indicatorRenderingFor(true, false, false, false)); // InternalFault
}

// In RUN only a bridge that hears no MSP shows the fault, in the window
// and after it. Every other condition never reaches the indicator; the walk over
// them is test_indicator_msp's.
static void only_msp_silence_is_degraded()
{
    const IndicatorRendering fault{IndicatorState::RunFault, false};

    // No MSP: red in the window and after it.
    TEST_ASSERT_TRUE(indicatorRenderingFor(false, false, true, true) == fault);
    TEST_ASSERT_TRUE(indicatorRenderingFor(false, false, true, false) == fault);

    // An internal fault still outranks the window blink.
    TEST_ASSERT_EQUAL(IndicatorState::InternalFault,
                      indicatorRenderingFor(true, false, false, true).state);
}

static void setup_is_a_repeating_double_blink_in_blue()
{
    Indicator ind;
    ind.assertState({IndicatorState::Setup, false});
    TEST_ASSERT_EQUAL(IndicatorColour::Blue, ind.colour());

    TEST_ASSERT_EQUAL_INT(100, ind.update(0));
    TEST_ASSERT_TRUE(ind.level());
    TEST_ASSERT_EQUAL_INT(100, ind.update(100));
    TEST_ASSERT_FALSE(ind.level());
    TEST_ASSERT_EQUAL_INT(100, ind.update(200));
    TEST_ASSERT_TRUE(ind.level());
    TEST_ASSERT_EQUAL_INT(700, ind.update(300));
    TEST_ASSERT_FALSE(ind.level());

    // 1000 ms is one full period.
    TEST_ASSERT_EQUAL_INT(100, ind.update(1000));
    TEST_ASSERT_TRUE(ind.level());
}

static void an_internal_fault_shows_as_the_degraded_state()
{
    // The indicator carries no fault code: an internal fault outranks Setup but
    // is not a pattern of its own.
    Indicator fault, internal;
    fault.assertState({IndicatorState::RunFault, false});
    internal.assertState({IndicatorState::InternalFault, false});
    TEST_ASSERT_EQUAL(fault.colour(), internal.colour());
    expectLockstep(fault, internal);
}

static void an_internal_fault_outranks_setup_and_setup_outranks_a_degraded_run()
{
    // The priority order. Setup with an internal fault shows the fault, not
    // Setup: Setup itself cannot function.
    TEST_ASSERT_EQUAL(IndicatorState::RunNormal, indicatorStateFor(false, false, false));
    TEST_ASSERT_EQUAL(IndicatorState::RunFault, indicatorStateFor(false, false, true));
    TEST_ASSERT_EQUAL(IndicatorState::Setup, indicatorStateFor(false, true, false));
    TEST_ASSERT_EQUAL(IndicatorState::Setup, indicatorStateFor(false, true, true));
    TEST_ASSERT_EQUAL(IndicatorState::InternalFault, indicatorStateFor(true, false, false));
    TEST_ASSERT_EQUAL(IndicatorState::InternalFault, indicatorStateFor(true, false, true));
    TEST_ASSERT_EQUAL(IndicatorState::InternalFault, indicatorStateFor(true, true, false));
    TEST_ASSERT_EQUAL(IndicatorState::InternalFault, indicatorStateFor(true, true, true));

    Indicator ind;
    ind.assertState(indicatorRenderingFor(true, true, false, false));
    TEST_ASSERT_EQUAL(IndicatorColour::Red, ind.colour());
    TEST_ASSERT_EQUAL_INT(600, ind.update(0)); // the fault's blink, not Setup's 100
}

static void the_period_does_not_drift_over_many_cycles()
{
    Indicator ind;
    ind.assertState({IndicatorState::RunFault, false});
    ind.update(0);

    for (uint32_t cycle = 1; cycle <= 100; cycle++)
    {
        const uint32_t t = cycle * 1200;
        TEST_ASSERT_EQUAL_INT(600, ind.update(t));
        TEST_ASSERT_TRUE(ind.level());
        TEST_ASSERT_EQUAL_INT(600, ind.update(t + 600));
        TEST_ASSERT_FALSE(ind.level());
    }
}

static void reasserting_the_same_rendering_does_not_restart_the_pattern()
{
    TEST_ASSERT_TRUE_MESSAGE(everWentDarkUnderReassert({IndicatorState::RunFault, false}),
                             "re-asserting RunFault at 20 Hz held the indicator solid on, "
                             "which is RunNormal's row");
    TEST_ASSERT_TRUE_MESSAGE(everWentDarkUnderReassert({IndicatorState::RunNormal, true}),
                             "re-asserting the open window at 20 Hz held the indicator solid on, "
                             "which is the closed window's row");
}

static void a_genuine_change_does_restart_the_pattern()
{
    Indicator ind;
    ind.assertState({IndicatorState::RunFault, false});
    ind.update(0);
    ind.update(900);
    TEST_ASSERT_FALSE(ind.level());

    // Clearing goes solid immediately, not at the end of the off-phase.
    ind.assertState({IndicatorState::RunNormal, false});
    TEST_ASSERT_TRUE(ind.level());
    TEST_ASSERT_EQUAL_INT(kIndicatorNever, ind.update(900));

    ind.assertState({IndicatorState::RunFault, false});
    TEST_ASSERT_EQUAL_INT(600, ind.update(900));
    TEST_ASSERT_TRUE(ind.level());
    TEST_ASSERT_EQUAL_INT(600, ind.update(1500));
    TEST_ASSERT_FALSE(ind.level());
}

static void a_very_late_call_resynchronises_in_one_pass()
{
    Indicator ind;
    ind.assertState({IndicatorState::RunFault, false});
    ind.update(0);

    const int next = ind.update(60000); // 50 whole periods later
    TEST_ASSERT_TRUE(next > 0);
    TEST_ASSERT_TRUE(next <= 600);
    TEST_ASSERT_TRUE(ind.level());
    TEST_ASSERT_EQUAL_INT(600, next);
}

static void the_pattern_survives_the_millis_wrap()
{
    const uint32_t justBeforeWrap = 0xFFFFFF00u;

    Indicator ind;
    ind.assertState({IndicatorState::RunFault, false});
    TEST_ASSERT_EQUAL_INT(600, ind.update(justBeforeWrap));
    TEST_ASSERT_TRUE(ind.level());

    // 0xFFFFFF00 + 600 wraps to 0x358.
    TEST_ASSERT_EQUAL_INT(600, ind.update(justBeforeWrap + 600));
    TEST_ASSERT_FALSE(ind.level());

    TEST_ASSERT_EQUAL_INT(600, ind.update(justBeforeWrap + 1200));
    TEST_ASSERT_TRUE(ind.level());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(run_normal_is_solid_on_and_green);
    RUN_TEST(run_fault_blinks_600_on_600_off_in_red);
    RUN_TEST(run_normal_with_the_window_open_blinks_the_faults_cadence_in_green);
    RUN_TEST(the_window_closing_takes_normal_solid_at_once);
    RUN_TEST(the_window_is_folded_away_outside_run_normal);
    RUN_TEST(only_msp_silence_is_degraded);
    RUN_TEST(setup_is_a_repeating_double_blink_in_blue);
    RUN_TEST(an_internal_fault_shows_as_the_degraded_state);
    RUN_TEST(an_internal_fault_outranks_setup_and_setup_outranks_a_degraded_run);
    RUN_TEST(the_period_does_not_drift_over_many_cycles);
    RUN_TEST(reasserting_the_same_rendering_does_not_restart_the_pattern);
    RUN_TEST(a_genuine_change_does_restart_the_pattern);
    RUN_TEST(a_very_late_call_resynchronises_in_one_pass);
    RUN_TEST(the_pattern_survives_the_millis_wrap);
    return UNITY_END();
}
