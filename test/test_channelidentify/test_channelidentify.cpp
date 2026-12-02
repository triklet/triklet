// ChannelIdentify: it starts only on an explicit action, polls at the bridge's
// one control rate, finds which channel moved, rejects in two distinct ways,
// runs two clocks (the acquisition timeout and the client's lease), and its
// confirmation re-baselines without a press.

#include <unity.h>

#include "ChannelIdentify.h"
#include "ControlPolicy.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint8_t kAuxChannels = 8;
// The bridge's one MSP_RC period (fcLinkService): Identify has no rate of
// its own.
const uint32_t kPollMs = 100;

struct Rig
{
    ChannelIdentify l;
    uint32_t t;
    uint32_t period;
    uint16_t aux[kAuxChannels];
    bool valid;
    bool holdLease;
    uint32_t epoch;

    explicit Rig(uint32_t periodMs = kPollMs, uint32_t leaseMs = ChannelIdentify::kLeaseMs)
        : l(leaseMs), t(0), period(periodMs), valid(true), holdLease(true), epoch(1)
    {
        for (int i = 0; i < kAuxChannels; i++)
            aux[i] = 1500;
    }

    ControlSample sample() const
    {
        ControlSample s;
        s.count = (uint8_t)(ControlSample::kFirstAuxIndex + kAuxChannels);
        for (int i = 0; i < ControlSample::kFirstAuxIndex; i++)
            s.values[i] = 1500;
        for (int i = 0; i < kAuxChannels; i++)
        {
            s.values[ControlSample::kFirstAuxIndex + i] = aux[i];
        }
        s.valid = valid;
        s.epoch = epoch;
        return s;
    }

    void feed(int n = 1)
    {
        for (int i = 0; i < n; i++)
        {
            if (holdLease)
                l.refreshLease(t);
            const ControlSample s = sample();
            l.update(s, t);
            t += period;
        }
    }

    void baseline()
    {
        l.start(t);
        feed(ChannelIdentify::kBaselineSamples);
    }
};

} // namespace

// ---- the baseline ----------------------------------------------------------

static void the_baseline_is_a_median_of_five_and_assumes_no_nominal_value()
{
    // 1000/1500/2000 are not assumed. This one sits at 1487.
    Rig r;
    r.l.start(r.t);
    // The outlier is first, so taking the first value lands 287 us away.
    const uint16_t jitter[5] = {1200, 1489, 1487, 1486, 1488};
    for (int i = 0; i < 5; i++)
    {
        r.aux[0] = jitter[i];
        r.feed();
    }

    TEST_ASSERT_EQUAL_MESSAGE(1487, r.l.baselineFor(1),
                              "the baseline was not the median of five observed samples");
}

static void the_moved_threshold_is_inclusive_at_exactly_100_microseconds()
{
    Rig r;
    r.baseline();
    r.aux[0] = 1600; // exactly kMovedUs from the 1500 baseline
    r.feed(ChannelIdentify::kMovedSamples);

    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Identified, (int)r.l.state(),
                              "a movement of exactly 100 us was not a movement");
    TEST_ASSERT_EQUAL(1, r.l.aux());
}

// ---- one channel, and two rejected -----------------------------------------

static void one_moved_channel_is_identified()
{
    Rig r;
    r.baseline();
    r.aux[2] = 1900;
    r.feed(ChannelIdentify::kMovedSamples);

    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Identified, (int)r.l.state(),
                              "a single moved channel was not identified");
    TEST_ASSERT_EQUAL_MESSAGE(3, r.l.aux(), "the wrong AUX was identified");
}

static void two_moved_channels_are_rejected_rather_than_guessed()
{
    Rig r;
    r.baseline();
    r.aux[2] = 1900; // the larger movement, and the higher index
    r.aux[0] = 1650;
    r.feed(ChannelIdentify::kMovedSamples);

    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Rejected, (int)r.l.state(),
                              "two moved channels produced an identification");
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::Rejection::Ambiguous,
                              (int)r.l.rejection(),
                              "an ambiguous operation was not reported as ambiguous");
    TEST_ASSERT_EQUAL_MESSAGE(0, r.l.aux(),
                              "the bridge guessed a channel from an ambiguous operation");
}

// The ambiguous rejection refuses to choose, not to say: it keeps which
// channels moved so the page can name them, and the next operation starts
// without them.
static void an_ambiguous_rejection_names_the_channels_that_moved()
{
    Rig r;
    r.baseline();
    TEST_ASSERT_EQUAL_UINT32(0, r.l.movedMask());

    r.aux[2] = 1900;
    r.feed(ChannelIdentify::kMovedSamples);
    TEST_ASSERT_EQUAL_UINT32(1u << 2, r.l.movedMask());

    r.aux[0] = 1650;
    r.feed(ChannelIdentify::kMovedSamples);
    TEST_ASSERT_EQUAL((int)ChannelIdentify::Rejection::Ambiguous, (int)r.l.rejection());
    TEST_ASSERT_EQUAL_UINT32((1u << 0) | (1u << 2), r.l.movedMask());

    r.feed(10); // a rejected operation takes no more evidence
    TEST_ASSERT_EQUAL_UINT32((1u << 0) | (1u << 2), r.l.movedMask());

    r.l.start(r.t);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.l.movedMask(),
                                     "a new operation inherited the last one's channels");
}

static void a_second_channel_moving_after_the_first_is_still_ambiguous()
{
    // Not by first to cross the threshold. The identification stands
    // only until the user confirms it, and a second control moved before then
    // makes the operation ambiguous rather than being ignored.
    Rig r;
    r.baseline();
    r.aux[2] = 1900;
    r.feed(ChannelIdentify::kMovedSamples);
    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Identified, (int)r.l.state());

    r.feed(10); // held, and still identified
    TEST_ASSERT_EQUAL(3, r.l.aux());

    r.aux[0] = 1650;
    r.feed(ChannelIdentify::kMovedSamples);
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Rejected, (int)r.l.state(),
                              "the first channel to cross was kept when a second one moved");
    TEST_ASSERT_EQUAL((int)ChannelIdentify::Rejection::Ambiguous, (int)r.l.rejection());
    TEST_ASSERT_EQUAL(0, r.l.aux());
}

static void a_movement_below_the_threshold_is_not_a_movement()
{
    Rig r;
    r.baseline();
    r.aux[0] = 1599; // 99 us, one short of the 100 us movement threshold
    r.feed(ChannelIdentify::kMovedSamples);
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Acquiring, (int)r.l.state(),
                              "a 99 us movement was treated as a deliberate exercise");

    // Held to the timeout it is still nothing: move a control at all.
    r.feed(400);
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::Rejection::NoMovement,
                              (int)r.l.rejection(),
                              "a sub-threshold drift was reported as something other than no movement");
}

static void one_sample_across_the_threshold_is_not_a_movement()
{
    // Alternating single-sample blips. Latching from one sample shows as an
    // identification; never resetting the run shows too.
    Rig r;
    r.baseline();
    for (int i = 0; i < 300; i++)
    {
        r.aux[0] = (i % 2) ? 1900 : 1500;
        r.feed(1);
    }

    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Rejected, (int)r.l.state());
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::Rejection::NoMovement,
                              (int)r.l.rejection(),
                              "single-sample excursions satisfied the two-consecutive-sample rule");
}

static void a_run_broken_by_a_baseline_sample_starts_again()
{
    Rig r;
    r.baseline();
    r.aux[0] = 1900;
    r.feed(1);
    r.aux[0] = 1500;
    r.feed(1); // breaks the run
    r.aux[0] = 1900;
    r.feed(1);
    r.aux[0] = 1500;
    r.feed(300);

    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::Rejection::NoMovement,
                              (int)r.l.rejection(),
                              "a non-consecutive pair of samples counted as a movement");
}

static void an_unqualified_sample_breaks_the_movement_run()
{
    // The two-consecutive-sample movement rule is over qualified samples too,
    // so a displaced pair either side of a dropped poll is not a movement.
    Rig r;
    r.baseline();
    r.aux[0] = 1900;
    r.feed(1);
    r.valid = false;
    r.feed(1);
    r.valid = true;
    r.feed(1);
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Acquiring, (int)r.l.state(),
                              "a movement run survived a poll that produced no sample");

    r.aux[0] = 1500;
    r.feed(400);
    TEST_ASSERT_EQUAL((int)ChannelIdentify::Rejection::NoMovement, (int)r.l.rejection());
}

// ---- the bridge's one rate -------------------------------------------------

static void a_movement_held_over_two_polls_is_seen_at_the_bridges_rate()
{
    // Two samples at the bridge's 10 Hz is 200 ms, which is the movement rule's
    // two consecutive samples; a hand moving a switch holds it far longer.
    Rig r;
    r.baseline();

    const uint32_t began = r.t;
    r.aux[0] = 1900;
    r.feed(2);
    TEST_ASSERT_EQUAL_MESSAGE(200, r.t - began, "the movement was not 200 ms long");
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Identified, (int)r.l.state(),
                              "a movement held over two polls was not identified");
}

// ---- two clocks, both independent of the samples ---------------------------

static void the_operation_times_out_when_the_samples_stop()
{
    // Both deadlines have to fire when MSP_RC has stopped: one that times out
    // only on a sample stays open forever exactly when the FC has gone.
    Rig r;
    const uint32_t started = r.t; // start() stamps before the baseline samples
    r.baseline();
    TEST_ASSERT_TRUE(r.l.active());

    for (uint32_t i = 0; i < ChannelIdentify::kAcquisitionMs; i += 100)
    {
        r.l.refreshLease(started + i); // the setup page is still open
        r.l.tick(started + i);
    }
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Acquiring, (int)r.l.state(),
                              "the operation ended before the acquisition timeout");

    const uint32_t t = started + ChannelIdentify::kAcquisitionMs;
    r.l.refreshLease(t);
    r.l.tick(t);
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Rejected, (int)r.l.state(),
                              "the acquisition timeout did not fire without a sample to carry it");
    TEST_ASSERT_EQUAL((int)ChannelIdentify::Rejection::NoMovement, (int)r.l.rejection());
}

static void the_lease_expires_without_a_sample_to_carry_it()
{
    Rig r;
    r.baseline();
    r.l.refreshLease(r.t);
    r.l.tick(r.t + ChannelIdentify::kLeaseMs);
    TEST_ASSERT_TRUE_MESSAGE(r.l.active(), "the lease expired early");

    r.l.tick(r.t + ChannelIdentify::kLeaseMs + 1);
    TEST_ASSERT_FALSE_MESSAGE(r.l.active(),
                              "a closed setup page left the operation open because polling had stopped");
}

static void a_caller_sets_a_longer_lease()
{
    const uint32_t lease = 6000;
    Rig r(kPollMs, lease);
    r.baseline();
    r.l.refreshLease(r.t);
    r.l.tick(r.t + lease);
    TEST_ASSERT_TRUE_MESSAGE(r.l.active(), "the caller's lease expired early");

    r.l.tick(r.t + lease + 1);
    TEST_ASSERT_FALSE_MESSAGE(r.l.active(), "the caller's lease did not end the operation");
}

static void an_identified_channel_is_not_timed_out_but_is_leased()
{
    // The acquisition timeout bounds acquisition; an identification awaits the
    // user, and only the lease bounds how long the page may take to confirm it.
    Rig r;
    r.baseline();
    r.aux[0] = 1900;
    r.feed(2);
    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Identified, (int)r.l.state());

    r.feed(400); // 20 s with the page open
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Identified, (int)r.l.state(),
                              "the acquisition timeout ended an identification the user had not yet confirmed");

    r.holdLease = false;
    r.feed(63);
    TEST_ASSERT_FALSE_MESSAGE(r.l.active(),
                              "an identified operation outlived its lease while samples kept arriving");
    TEST_ASSERT_EQUAL_MESSAGE(0, r.l.aux(),
                              "the abandoned operation left its identification behind");
}

// ---- the qualification epoch -----------------------------------------------

static void a_movement_run_does_not_span_an_epoch()
{
    // One qualified sample before the discontinuity and one after are two
    // observations, but not two consecutive ones.
    Rig r;
    r.baseline();
    r.aux[0] = 1900;
    r.feed(1);

    r.epoch = 2;
    r.feed(1);
    TEST_ASSERT_NOT_EQUAL_MESSAGE((int)ChannelIdentify::State::Identified,
                                  (int)r.l.state(),
                                  "a movement run spanned a qualification discontinuity");

    // Only a whole sequence inside the new epoch may identify, and its
    // baseline is wherever the control now rests rather than where it rested
    // before -- so the held 1900 is the baseline and 1700 is the movement.
    r.feed(4);
    r.aux[0] = 1700;
    r.feed(ChannelIdentify::kMovedSamples);
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Identified, (int)r.l.state(),
                              "identification did not resume inside the new epoch");
    TEST_ASSERT_EQUAL(1900, r.l.baselineFor(1));
}

static void an_unconfirmed_identification_does_not_survive_an_epoch()
{
    // Committing it would commit a mapping from a control stream that no longer
    // exists. Confirmation is cheap, so a fresh demonstration is the boundary.
    Rig r;
    r.baseline();
    r.aux[0] = 1900;
    r.feed(ChannelIdentify::kMovedSamples);
    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Identified, (int)r.l.state());

    r.epoch = 2;
    r.feed(1);
    TEST_ASSERT_NOT_EQUAL_MESSAGE((int)ChannelIdentify::State::Identified,
                                  (int)r.l.state(), "an unconfirmed identification survived a re-qualification");
    TEST_ASSERT_EQUAL_MESSAGE(0, r.l.aux(),
                              "the discarded identification still named a channel");
}

static void epoch_changes_do_not_restart_the_acquisition_deadline()
{
    // Otherwise repeated link interruptions make a bounded acquisition
    // unbounded. The deadline stays anchored to operation start.
    Rig r;
    const uint32_t started = r.t;
    r.l.start(r.t);

    for (int i = 0; i < 130; i++) // 13 s of re-qualification every sample
    {
        r.epoch = (uint32_t)(2 + i);
        r.feed(1);
    }
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Baselining,
                              (int)r.l.state(), "the churn produced an identification");

    while (r.t <= started + ChannelIdentify::kAcquisitionMs)
        r.feed(1);
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Rejected, (int)r.l.state(),
                              "epoch changes extended a bounded acquisition past its 15 s");
}

static void an_input_that_never_qualifies_still_times_out()
{
    // The transmitter is off for the whole operation, so the detector never
    // leaves baselining -- where the acquisition timeout has to reach.
    Rig r;
    const uint32_t started = r.t;
    r.l.start(r.t);
    r.valid = false;

    while (r.t <= started + ChannelIdentify::kAcquisitionMs)
        r.feed(1);
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Rejected, (int)r.l.state(),
                              "an operation whose input never qualified ran past its timeout");
    TEST_ASSERT_EQUAL((int)ChannelIdentify::Rejection::NoMovement, (int)r.l.rejection());
}

// ---- the lease, abandonment, and the explicit start ------------------------

static void the_operation_is_abandoned_when_the_lease_expires()
{
    Rig r;
    r.baseline();
    r.holdLease = false; // the page is closed; nobody sends a cancel

    r.feed(ChannelIdentify::kLeaseMs / kPollMs - 1); // just under 3.0 s
    TEST_ASSERT_TRUE_MESSAGE(r.l.active(), "the lease expired early");

    r.feed(2);
    TEST_ASSERT_FALSE_MESSAGE(r.l.active(),
                              "an Identify operation outlived its lease and held MSP_RC");
    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Idle, (int)r.l.state());
}

static void a_refreshed_lease_keeps_the_operation_open()
{
    Rig r;
    r.baseline();
    r.feed(300); // 30 s with the client refreshing every sample
    TEST_ASSERT_TRUE_MESSAGE(r.l.active(),
                             "a live client's operation was abandoned");
}

static void an_explicit_cancel_changes_no_configuration()
{
    Rig r;
    r.baseline();
    r.aux[0] = 1900;
    r.feed(2);
    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Identified, (int)r.l.state());

    r.l.abandon();
    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Idle, (int)r.l.state());
    TEST_ASSERT_EQUAL_MESSAGE(0, r.l.aux(),
                              "an abandoned operation left an identification behind");
    TEST_ASSERT_FALSE(r.l.active());
}

static void identification_does_not_start_without_an_explicit_action()
{
    // Normal RC activity outside an active operation shall never
    // alter persistent bridge configuration.
    Rig r;
    r.aux[0] = 1900;
    r.feed(50);
    TEST_ASSERT_EQUAL_MESSAGE((int)ChannelIdentify::State::Idle, (int)r.l.state(),
                              "RC movement started an Identify operation on its own");
}

// ---- confirmation is a re-baseline -----------------------------------------

namespace
{

ControlSample auxSample(uint16_t v, uint32_t epoch)
{
    ControlSample s;
    s.count = (uint8_t)(ControlSample::kFirstAuxIndex + kAuxChannels);
    for (int i = 0; i < ControlSample::kFirstAuxIndex; i++)
        s.values[i] = 1500;
    for (int i = 0; i < kAuxChannels; i++)
        s.values[ControlSample::kFirstAuxIndex + i] = 1500;
    s.values[ControlSample::kFirstAuxIndex] = v;
    s.valid = true;
    s.epoch = epoch;
    return s;
}

} // namespace

static void confirmation_re_baselines_and_emits_no_press()
{
    // The identified channel is assigned with a range the user entered; the
    // control is sitting inside that range at the moment of confirmation, and
    // confirmation takes the re-baseline path -- here, the policy's
    // configure() -- so the first sample after it never emits a press.
    Rig r;
    r.baseline();
    r.aux[0] = 1893;
    r.feed(ChannelIdentify::kMovedSamples);
    TEST_ASSERT_EQUAL((int)ChannelIdentify::State::Identified, (int)r.l.state());
    TEST_ASSERT_EQUAL(1, r.l.aux());

    ControlPolicy::Config c;
    c.aux = r.l.aux();
    c.range = {1800, 2000};

    ControlPolicy policy;
    policy.update(auxSample(1200, 7), 900); // whatever it was doing before
    policy.configure(c);

    uint32_t presses = 0;
    for (uint32_t i = 0; i < 10; i++)
    {
        if (policy.update(auxSample(1893, 7), 1000 + i * 50).kind == ControlEventKind::Press)
            presses++;
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, presses,
                                     "confirming an assignment generated a press from the current position");
    TEST_ASSERT_TRUE_MESSAGE(policy.active(),
                             "confirmation did not adopt the current position as the baseline");
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_baseline_is_a_median_of_five_and_assumes_no_nominal_value);
    RUN_TEST(the_moved_threshold_is_inclusive_at_exactly_100_microseconds);
    RUN_TEST(one_moved_channel_is_identified);
    RUN_TEST(two_moved_channels_are_rejected_rather_than_guessed);
    RUN_TEST(an_ambiguous_rejection_names_the_channels_that_moved);
    RUN_TEST(a_second_channel_moving_after_the_first_is_still_ambiguous);
    RUN_TEST(a_movement_below_the_threshold_is_not_a_movement);
    RUN_TEST(one_sample_across_the_threshold_is_not_a_movement);
    RUN_TEST(a_run_broken_by_a_baseline_sample_starts_again);
    RUN_TEST(an_unqualified_sample_breaks_the_movement_run);
    RUN_TEST(a_movement_held_over_two_polls_is_seen_at_the_bridges_rate);
    RUN_TEST(the_operation_times_out_when_the_samples_stop);
    RUN_TEST(the_lease_expires_without_a_sample_to_carry_it);
    RUN_TEST(a_caller_sets_a_longer_lease);
    RUN_TEST(an_identified_channel_is_not_timed_out_but_is_leased);
    RUN_TEST(a_movement_run_does_not_span_an_epoch);
    RUN_TEST(an_unconfirmed_identification_does_not_survive_an_epoch);
    RUN_TEST(epoch_changes_do_not_restart_the_acquisition_deadline);
    RUN_TEST(an_input_that_never_qualifies_still_times_out);
    RUN_TEST(the_operation_is_abandoned_when_the_lease_expires);
    RUN_TEST(a_refreshed_lease_keeps_the_operation_open);
    RUN_TEST(an_explicit_cancel_changes_no_configuration);
    RUN_TEST(identification_does_not_start_without_an_explicit_action);
    RUN_TEST(confirmation_re_baselines_and_emits_no_press);
    return UNITY_END();
}
