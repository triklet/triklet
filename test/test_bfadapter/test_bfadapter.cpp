// Betaflight's control input driven over real MSP frames: the poll, the RX
// failsafe guard that freezes control, a failsafe substitution acted on as the
// pilot's configured value, and Betaflight's startup qualification.

#include <unity.h>

#include "BetaflightControlPoll.h"
#include "FcDialect.h"
#include "FcExchange.h"
#include "MspDeadline.h"
#include "MspWireFc.h"
#include "msp_ids.h"

void setUp()
{
    mspWire = MspWire();
}
void tearDown() {}

namespace
{

// The 2.0 s identification deadline, which also bounds a local Setup
// authority's arming reading.
const uint32_t kReadingBoundMs = 2000;

// The dialect, the control poll and their order, composed as FcLink composes
// them for one firmware.
struct BetaflightAdapter
{
    static const uint8_t kFailsafeConfigAttempts = BetaflightControlPoll::kFailsafeConfigAttempts;
    static const uint8_t kBoxIdsAttempts = BetaflightControlPoll::kBoxIdsAttempts;

    BetaflightDialect dialect;
    BetaflightControlPoll control;
    FcExchange exchange;

    BetaflightAdapter(MspClient &msp, uint32_t pollMs)
        : dialect(msp), control(msp, pollMs), exchange(msp, dialect, &control) {}

    void update(uint32_t now) { exchange.update(now); }
    void redetected() { exchange.redetected(); }
    bool takeSample(ControlSample &out) { return control.takeSample(out); }
    bool qualified() const { return control.qualified(); }
    void requestArmedReading(uint32_t deadline) { control.requestArmedReading(deadline); }
    bool takeArmedReading(ArmedReading &out) { return control.takeArmedReading(out); }
    bool armBitKnown() const { return control.armBitKnown(); }
    uint8_t armBit() const { return control.armBit(); }
};

struct Rig
{
    MspWireFc fc;
    MspClient msp;
    BetaflightAdapter adapter;
    uint32_t now;

    explicit Rig(uint32_t pollMs = 100)
        : fc(), msp(kMspDeadlineMs), adapter(msp, pollMs), now(0) {}

    void step(uint32_t dt)
    {
        now += dt;
        adapter.update(now);
    }

    // Runs until the adapter completes a poll, or the budget is spent.
    bool poll(ControlSample &s, uint32_t dt = 1, uint32_t budget = 1000)
    {
        for (uint32_t i = 0; i < budget; i++)
        {
            step(dt);
            if (adapter.takeSample(s))
                return true;
        }
        return false;
    }

    void runUntil(uint32_t until, uint32_t dt = 5)
    {
        ControlSample s;
        while (now < until)
        {
            step(dt);
            adapter.takeSample(s);
        }
    }

    // Condition A: the guard is seen asserted and then seen clear.
    bool qualifyByConditionA()
    {
        ControlSample s;
        fc.setRxFailsafeAsserted(true);
        if (!poll(s))
            return false;
        fc.setRxFailsafeAsserted(false);
        for (int i = 0; i < 4 && !adapter.qualified(); i++)
        {
            if (!poll(s))
                return false;
        }
        return adapter.qualified();
    }
};

} // namespace

void nothing_is_published_valid_before_qualification()
{
    Rig r;

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_FALSE(r.adapter.qualified());
    TEST_ASSERT_EQUAL_UINT8(0, s.count);
}

void an_asserted_then_clear_guard_qualifies_on_condition_a()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(s.valid);
    TEST_ASSERT_EQUAL_UINT8(8, s.count);
    TEST_ASSERT_EQUAL_UINT16(1500, s.values[0]);
}

void the_snapshot_that_qualifies_is_itself_the_first_published()
{
    Rig r;
    ControlSample s;

    r.fc.setRxFailsafeAsserted(true);
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(s.valid);

    const uint16_t v[8] = {1500, 1500, 1500, 1500, 1900, 1500, 1500, 1500};
    r.fc.setRc(v, 8);
    r.fc.setRxFailsafeAsserted(false);

    // Qualification establishes the baseline from the snapshot that qualified,
    // not from the poll after it, which a switch moving at poll rate would
    // differ from.
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());
    TEST_ASSERT_TRUE(s.valid);
    TEST_ASSERT_EQUAL_UINT16(1900, s.values[4]);
}

void the_grace_uses_the_failsafe_delay_the_fc_reported()
{
    // 10.0 s of failsafe_delay. Had the read not reached the qualification
    // machine before the condition-B interval opened, the grace would be the
    // 100 ms floor plus a 200 ms margin and this would qualify almost at once.
    Rig r;
    r.fc.setFailsafeDelay(100);

    r.runUntil(5000);
    TEST_ASSERT_FALSE(r.adapter.qualified());

    r.runUntil(11000);
    TEST_ASSERT_TRUE(r.adapter.qualified());
}

void a_failsafe_config_that_will_not_read_leaves_condition_a_only()
{
    Rig r;
    r.fc.setReply(MSP_FAILSAFE_CONFIG, MspWireFc::Reply::Silent);

    // Three attempts, a deadline each with the 1.0 s backoff between, then the
    // read is declared unavailable and polling starts.
    r.runUntil(30000);
    TEST_ASSERT_EQUAL_UINT32(BetaflightAdapter::kFailsafeConfigAttempts,
                             r.fc.requestCount(MSP_FAILSAFE_CONFIG));

    // No safe fallback grace, so a guard that has only ever been clear
    // never qualifies however long it stays that way.
    TEST_ASSERT_FALSE(r.adapter.qualified());
    TEST_ASSERT_TRUE(r.fc.requestCount(MSP_STATUS) > 10);

    TEST_ASSERT_TRUE(r.qualifyByConditionA());
}

void the_first_qualified_sample_carries_a_new_epoch()
{
    Rig r;

    ControlSample before;
    TEST_ASSERT_TRUE(r.poll(before));
    TEST_ASSERT_FALSE(before.valid);

    TEST_ASSERT_TRUE(r.qualifyByConditionA());

    ControlSample after;
    TEST_ASSERT_TRUE(r.poll(after));
    TEST_ASSERT_TRUE(after.valid);
    TEST_ASSERT_TRUE(after.epoch > before.epoch);
}

void a_freeze_and_its_recovery_advance_the_epoch_once()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    const uint32_t first = s.epoch;

    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_EQUAL_UINT32(first, s.epoch); // an ordinary poll does not

    r.fc.setRxFailsafeAsserted(true);
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(s.valid);

    r.fc.setRxFailsafeAsserted(false);
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(s.valid);
    TEST_ASSERT_EQUAL_UINT32(first + 1, s.epoch);
}

void a_poll_whose_status_is_asserted_reads_no_channel_data()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());

    r.fc.setRxFailsafeAsserted(true);
    r.fc.resetCounts();

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_STATUS));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RC));
}

void a_sample_read_as_the_guard_asserts_is_acted_on()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());

    // Betaflight substitutes the channel data before it raises the failsafe
    // flag, which makes a straddle possible: the status read clear and the
    // guard asserts while MSP_RC is in flight, so the channels may carry the
    // FC's failsafe substitution. That is the pilot's configured value:
    // published, and the next poll's status freezes.
    const uint32_t rc = r.fc.requestCount(MSP_RC);
    bool flipped = false;
    ControlSample s;
    bool got = false;
    for (uint32_t i = 0; i < 1000 && !got; i++)
    {
        r.step(1);
        if (!flipped && r.fc.requestCount(MSP_RC) > rc)
        {
            r.fc.setRxFailsafeAsserted(true);
            flipped = true;
        }
        got = r.adapter.takeSample(s);
    }

    TEST_ASSERT_TRUE(flipped);
    TEST_ASSERT_TRUE(got);
    TEST_ASSERT_TRUE_MESSAGE(s.valid, "a sample read under a clear status was discarded");

    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE_MESSAGE(s.valid, "the next poll did not freeze on the asserted guard");
}

// A poll is one status and the channels it covers; nothing re-reads the guard.
void every_qualified_poll_is_one_status_and_one_rc()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    r.fc.resetCounts();

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(s.valid);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_STATUS));
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_RC));
}

void an_unqualified_poll_is_the_same_poll()
{
    // Qualification observes the poll that control reads, not a heavier one.
    Rig r;
    r.runUntil(300);
    r.fc.resetCounts();

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_STATUS));
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_RC));
}

void the_guard_is_found_when_the_build_emits_extended_flag_bytes()
{
    Rig r;
    r.fc.setExtendedFlagBytes(3);

    TEST_ASSERT_TRUE(r.qualifyByConditionA());

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(s.valid);
}

void a_status_the_fc_refuses_is_a_failed_observation()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Error);

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(s.valid);
}

void every_completed_poll_publishes_exactly_one_sample()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(r.adapter.takeSample(s)); // and not a second time
}

void a_redetected_fc_re_reads_the_config_and_starts_unqualified()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    r.fc.resetCounts();

    r.adapter.redetected();
    TEST_ASSERT_FALSE(r.adapter.qualified());

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_FAILSAFE_CONFIG));

    TEST_ASSERT_TRUE(r.qualifyByConditionA());
}

void an_rc_read_that_fails_does_not_count_as_a_clear_guard()
{
    Rig r;
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);
    r.fc.setFailsafeDelay(0); // grace is the 100 ms floor plus a 200 ms margin

    r.runUntil(30000, 10);
    TEST_ASSERT_FALSE(r.adapter.qualified());
}

// ---- the armed reading: one per Setup request, never a poll -----------------

namespace
{

// Requests one reading and runs the adapter until it arrives, counting the
// polls that completed meanwhile so a test can say what the reading cost.
bool readArmed(Rig &r, ArmedReading &out, uint32_t *samples = nullptr,
               uint32_t budget = 20000, uint32_t boundMs = kReadingBoundMs)
{
    r.adapter.requestArmedReading(r.now + boundMs);
    for (uint32_t i = 0; i < budget; i++)
    {
        r.step(1);
        ControlSample s;
        if (r.adapter.takeSample(s) && samples != nullptr)
            (*samples)++;
        if (r.adapter.takeArmedReading(out))
            return true;
    }
    return false;
}

} // namespace

void the_arm_bit_is_located_by_permanent_id_and_not_assumed_to_be_bit_zero()
{
    Rig r;
    const uint8_t boxes[] = {3, 0, 27}; // ARM is the SECOND active box
    r.fc.setBoxIds(boxes, 3);
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    TEST_ASSERT_TRUE(r.adapter.armBitKnown());
    TEST_ASSERT_EQUAL_UINT8(1, r.adapter.armBit());

    // The box at position 0 is on and ARM is not: an implementation that
    // hardcodes bit 0 reads this craft as armed.
    ArmedReading a = ArmedReading::Unknown;
    r.fc.setBfFlightModeFlags(1UL << 0);
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL_MESSAGE((int)ArmedReading::Disarmed, (int)a,
                              "an unrelated mode's bit was read as the arming interlock");

    r.fc.setBfFlightModeFlags(1UL << 1);
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Armed, (int)a);
}

void an_absent_arm_box_yields_unknown_never_disarmed()
{
    Rig r;
    const uint8_t boxes[] = {3, 27};
    r.fc.setBoxIds(boxes, 2);
    r.fc.setBfFlightModeFlags(0);
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    TEST_ASSERT_FALSE(r.adapter.armBitKnown());

    // An answer is final however long the bound: the same FC
    // asked again answers the same, and asking at every boundary is a poll.
    r.fc.resetCounts();
    uint32_t polls = 0;
    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(readArmed(r, a, &polls, 20000, 60000));
    TEST_ASSERT_EQUAL_MESSAGE((int)ArmedReading::Unknown, (int)a,
                              "a craft with no ARM box was read as DISARMED");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(polls + 1, r.fc.requestCount(MSP_STATUS),
                                     "an answer that reads nothing was asked again");
}

void a_status_too_short_to_carry_the_flags_yields_unknown()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    r.fc.setStatusPayloadCap(8);

    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
}

void an_unanswered_reading_resolves_unknown_inside_its_bound_and_is_not_asked_again()
{
    // Retried after the MSP post-terminal backoff only while an attempt can
    // start inside the bound, so UNKNOWN comes by the bound plus one deadline,
    // and nothing is asked once it has. test_inavadapter counts the attempts,
    // which here the polls' own status reads would blur.
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);

    const uint32_t asked = r.now;
    const uint32_t bound = 6000;
    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(readArmed(r, a, nullptr, 20000, bound));
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
    TEST_ASSERT_TRUE_MESSAGE(r.now - asked <= bound + kMspDeadlineMs,
                             "the reading outlived its bound");

    ControlSample s;
    for (int i = 0; i < 5000; i++)
    {
        r.step(1);
        r.adapter.takeSample(s);
        TEST_ASSERT_FALSE_MESSAGE(r.adapter.takeArmedReading(a),
                                  "a resolved reading was asked again without a request");
    }
}

void a_request_still_unsent_at_its_bound_resolves_unknown_there()
{
    // The MSP_BOXIDS ARM lookup runs ahead of the first poll boundary. A
    // request that boundary has not reached by its bound resolves UNKNOWN at
    // the bound, with no status sent for it.
    Rig r;
    r.fc.setReply(MSP_BOXIDS, MspWireFc::Reply::Silent);
    r.adapter.requestArmedReading(r.now + kReadingBoundMs);

    ArmedReading a = ArmedReading::Disarmed;
    ControlSample s;
    bool got = false;
    while (!got && r.now < 30000)
    {
        r.step(1);
        r.adapter.takeSample(s);
        got = r.adapter.takeArmedReading(a);
    }
    TEST_ASSERT_TRUE(got);
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
    TEST_ASSERT_EQUAL_UINT32(kReadingBoundMs, r.now);
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_STATUS));
}

void the_reading_is_its_own_transaction_and_never_a_poll()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    r.fc.resetCounts();

    // Without a request the status reads are the polls', one each.
    ControlSample s;
    for (int i = 0; i < 5; i++)
        TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_EQUAL_UINT32(5, r.fc.requestCount(MSP_STATUS));

    // One request is exactly one extra MSP_STATUS, and no poll's status read
    // is reused for it.
    r.fc.resetCounts();
    uint32_t polls = 0;
    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_TRUE(readArmed(r, a, &polls));
    TEST_ASSERT_EQUAL_UINT32(polls + 1, r.fc.requestCount(MSP_STATUS));
    TEST_ASSERT_EQUAL((int)ArmedReading::Disarmed, (int)a);
}

void a_reading_requested_mid_poll_lets_the_poll_finish_first()
{
    // One transaction outstanding, and a poll's channels read straight
    // behind its status: the reading goes at the next poll boundary.
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());

    const uint32_t rc = r.fc.requestCount(MSP_RC);
    bool requested = false;
    for (uint32_t i = 0; i < 1000 && !requested; i++)
    {
        r.step(1);
        if (r.fc.requestCount(MSP_RC) > rc)
        {
            r.adapter.requestArmedReading(r.now + kReadingBoundMs);
            requested = true;
        }
    }
    TEST_ASSERT_TRUE(requested);

    ControlSample s;
    ArmedReading a = ArmedReading::Unknown;
    bool sampleFirst = false;
    for (uint32_t i = 0; i < 1000; i++)
    {
        r.step(1);
        if (r.adapter.takeSample(s))
            sampleFirst = true;
        if (r.adapter.takeArmedReading(a))
            break;
    }
    TEST_ASSERT_TRUE_MESSAGE(sampleFirst, "the reading cut into a poll in flight");
    TEST_ASSERT_EQUAL((int)ArmedReading::Disarmed, (int)a);
}

void boxids_is_read_once_per_detection()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    r.runUntil(r.now + 5000);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_BOXIDS));

    // From nothing. The pilot may have changed modes between boots.
    r.adapter.redetected();
    TEST_ASSERT_FALSE(r.adapter.armBitKnown());
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    TEST_ASSERT_EQUAL_UINT32(2, r.fc.requestCount(MSP_BOXIDS));
}

void a_boxids_that_will_not_read_leaves_the_reading_unknown_and_control_intact()
{
    Rig r;
    r.fc.setReply(MSP_BOXIDS, MspWireFc::Reply::Silent);

    r.runUntil(30000);
    TEST_ASSERT_EQUAL_UINT32(BetaflightAdapter::kBoxIdsAttempts,
                             r.fc.requestCount(MSP_BOXIDS));

    // The lookup is for the interlock and for nothing else, so control
    // does not wait on it.
    TEST_ASSERT_TRUE(r.qualifyByConditionA());

    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
}

void a_redetection_resolves_a_pending_reading_as_unknown()
{
    Rig r;
    TEST_ASSERT_TRUE(r.qualifyByConditionA());
    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.adapter.requestArmedReading(r.now + kReadingBoundMs);
    r.step(1);

    r.adapter.redetected();
    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE_MESSAGE(r.adapter.takeArmedReading(a),
                             "a reading for an FC that is gone was left pending");
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(nothing_is_published_valid_before_qualification);
    RUN_TEST(an_asserted_then_clear_guard_qualifies_on_condition_a);
    RUN_TEST(the_snapshot_that_qualifies_is_itself_the_first_published);
    RUN_TEST(the_grace_uses_the_failsafe_delay_the_fc_reported);
    RUN_TEST(a_failsafe_config_that_will_not_read_leaves_condition_a_only);
    RUN_TEST(the_first_qualified_sample_carries_a_new_epoch);
    RUN_TEST(a_freeze_and_its_recovery_advance_the_epoch_once);
    RUN_TEST(a_poll_whose_status_is_asserted_reads_no_channel_data);
    RUN_TEST(a_sample_read_as_the_guard_asserts_is_acted_on);
    RUN_TEST(every_qualified_poll_is_one_status_and_one_rc);
    RUN_TEST(an_unqualified_poll_is_the_same_poll);
    RUN_TEST(the_guard_is_found_when_the_build_emits_extended_flag_bytes);
    RUN_TEST(a_status_the_fc_refuses_is_a_failed_observation);
    RUN_TEST(every_completed_poll_publishes_exactly_one_sample);
    RUN_TEST(a_redetected_fc_re_reads_the_config_and_starts_unqualified);
    RUN_TEST(an_rc_read_that_fails_does_not_count_as_a_clear_guard);
    RUN_TEST(the_arm_bit_is_located_by_permanent_id_and_not_assumed_to_be_bit_zero);
    RUN_TEST(an_absent_arm_box_yields_unknown_never_disarmed);
    RUN_TEST(a_status_too_short_to_carry_the_flags_yields_unknown);
    RUN_TEST(an_unanswered_reading_resolves_unknown_inside_its_bound_and_is_not_asked_again);
    RUN_TEST(a_request_still_unsent_at_its_bound_resolves_unknown_there);
    RUN_TEST(the_reading_is_its_own_transaction_and_never_a_poll);
    RUN_TEST(a_reading_requested_mid_poll_lets_the_poll_finish_first);
    RUN_TEST(boxids_is_read_once_per_detection);
    RUN_TEST(a_boxids_that_will_not_read_leaves_the_reading_unknown_and_control_intact);
    RUN_TEST(a_redetection_resolves_a_pending_reading_as_unknown);
    return UNITY_END();
}
