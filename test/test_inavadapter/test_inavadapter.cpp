// INAV's control input over real MSP frames: INAV qualifies once and then
// reads only channel data, because nothing substitutes values.

#include <unity.h>

#include "FcDialect.h"
#include "FcExchange.h"
#include "InavControlPoll.h"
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

// inav/src/main/fc/runtime_config.h at 8.0.1, as they appear on the wire.
const uint32_t kArmed = 0x00000004;
const uint32_t kRcLinkGuard = 0x00040000;

// The dialect, the control poll and their order, composed as FcLink composes
// them for one firmware.
struct InavAdapter
{
    InavDialect dialect;
    InavControlPoll control;
    FcExchange exchange;

    InavAdapter(MspClient &msp, uint32_t pollMs)
        : dialect(msp), control(msp, pollMs), exchange(msp, dialect, &control) {}

    void update(uint32_t now) { exchange.update(now); }
    void redetected() { exchange.redetected(); }
    bool takeSample(ControlSample &out) { return control.takeSample(out); }
    bool qualified() const { return control.qualified(); }
    void requestArmedReading(uint32_t deadline) { control.requestArmedReading(deadline); }
    bool takeArmedReading(ArmedReading &out) { return control.takeArmedReading(out); }
};

struct Rig
{
    MspWireFc fc;
    MspClient msp;
    InavAdapter adapter;
    uint32_t now;

    explicit Rig(uint32_t pollMs = 100)
        : fc(), msp(kMspDeadlineMs), adapter(msp, pollMs), now(0) {}

    void step(uint32_t dt)
    {
        now += dt;
        adapter.update(now);
    }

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
};

} // namespace

void a_disarmed_fc_with_a_clear_rc_link_guard_qualifies_at_once()
{
    Rig r;
    r.fc.setInavArmingFlags(0);

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());
    TEST_ASSERT_TRUE(s.valid);
    TEST_ASSERT_EQUAL_UINT8(8, s.count);
}

void the_rc_sample_concurrent_with_the_qualifying_status_is_the_baseline()
{
    // INAV qualification baselines from the MSP_RC read that follows the
    // status that qualified, not from a later poll.
    Rig r;
    r.fc.setInavArmingFlags(kRcLinkGuard);

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(s.valid);

    const uint16_t v[8] = {1500, 1500, 1500, 1500, 1234, 1500, 1500, 1500};
    r.fc.setRc(v, 8);
    r.fc.setInavArmingFlags(0);

    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(s.valid);
    TEST_ASSERT_EQUAL_UINT16(1234, s.values[4]);
}

void an_asserted_rc_link_guard_does_not_qualify()
{
    Rig r;
    r.fc.setInavArmingFlags(kRcLinkGuard);

    ControlSample s;
    for (int i = 0; i < 5; i++)
    {
        TEST_ASSERT_TRUE(r.poll(s));
        TEST_ASSERT_FALSE(s.valid);
    }
    TEST_ASSERT_FALSE(r.adapter.qualified());
}

void an_fc_that_rebooted_armed_cannot_qualify_until_it_disarms()
{
    // ARMING_DISABLED_RC_LINK is not maintained while armed, so a clear
    // guard proves nothing there. Known consequence, not a workaround.
    Rig r;
    r.fc.setInavArmingFlags(kArmed);

    ControlSample s;
    for (int i = 0; i < 5; i++)
    {
        TEST_ASSERT_TRUE(r.poll(s));
    }
    TEST_ASSERT_FALSE(r.adapter.qualified());

    r.fc.setInavArmingFlags(0);
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());
}

void arming_after_qualification_does_not_withdraw_it()
{
    Rig r;
    r.fc.setInavArmingFlags(0);

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());

    r.fc.setInavArmingFlags(kArmed | kRcLinkGuard);
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());
    TEST_ASSERT_TRUE(s.valid);
}

void status_polling_stops_once_the_input_is_qualified()
{
    Rig r;
    r.fc.setInavArmingFlags(0);

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    r.fc.resetCounts();

    for (int i = 0; i < 3; i++)
    {
        TEST_ASSERT_TRUE(r.poll(s));
    }
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP2_INAV_STATUS));
    TEST_ASSERT_EQUAL_UINT32(3, r.fc.requestCount(MSP_RC));
}

void the_status_request_goes_out_as_v2_native()
{
    Rig r;
    r.fc.setInavArmingFlags(kRcLinkGuard);

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.fc.requestCount(MSP2_INAV_STATUS) > 0);
}

void a_status_the_fc_will_not_answer_leaves_the_input_unqualified()
{
    Rig r;
    r.fc.setInavArmingFlags(0);
    r.fc.setReply(MSP2_INAV_STATUS, MspWireFc::Reply::Silent);

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s, 10, 2000));
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_FALSE(r.adapter.qualified());
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RC));
}

void a_gap_in_the_channel_stream_advances_the_epoch()
{
    Rig r;
    r.fc.setInavArmingFlags(0);

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    const uint32_t first = s.epoch;

    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_EQUAL_UINT32(first, s.epoch);

    r.fc.setReply(MSP_RC, MspWireFc::Reply::Error);
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_FALSE(s.valid);
    const uint32_t refused = r.now;

    // The MSP post-terminal backoff sits between the refusal and the retry, so
    // the gap is a full second and not one poll period.
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Answer);
    TEST_ASSERT_TRUE(r.poll(s, 1, 3000));
    TEST_ASSERT_TRUE(r.now - refused >= PostTerminalRetry::kBackoffMs);
    TEST_ASSERT_TRUE(s.valid);
    TEST_ASSERT_EQUAL_UINT32(first + 1, s.epoch);
}

void a_redetected_fc_polls_status_again_and_starts_unqualified()
{
    Rig r;
    r.fc.setInavArmingFlags(0);

    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());

    r.fc.resetCounts();
    r.adapter.redetected();
    TEST_ASSERT_FALSE(r.adapter.qualified());

    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.fc.requestCount(MSP2_INAV_STATUS) > 0);
    TEST_ASSERT_TRUE(r.adapter.qualified());
}

// ---- the armed reading: bit 2 of armingFlags in MSP2_INAV_STATUS -----------

namespace
{

// Deliberately NOT in msp_ids.h: the MSP allowlist does not list it, and it
// truncates the armingFlags word. Named here only to prove it is never sent.
const uint16_t kMspStatusEx = 150;

bool readArmed(Rig &r, ArmedReading &out, uint32_t budget = 20000,
               uint32_t boundMs = kReadingBoundMs)
{
    r.adapter.requestArmedReading(r.now + boundMs);
    for (uint32_t i = 0; i < budget; i++)
    {
        r.step(1);
        ControlSample s;
        r.adapter.takeSample(s);
        if (r.adapter.takeArmedReading(out))
            return true;
    }
    return false;
}

} // namespace

void armed_is_bit_two_of_the_full_arming_word()
{
    Rig r;
    r.fc.setInavArmingFlags(0);
    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());

    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Disarmed, (int)a);

    r.fc.setInavArmingFlags(kArmed);
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Armed, (int)a);

    // WAS_EVER_ARMED (bit 3) and the RC-link guard are neighbours, not ARMED.
    r.fc.setInavArmingFlags((1UL << 3) | kRcLinkGuard);
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL_MESSAGE((int)ArmedReading::Disarmed, (int)a,
                              "a neighbouring arming flag was read as ARMED");
}

void a_status_too_short_to_carry_the_word_yields_unknown()
{
    Rig r;
    r.fc.setInavArmingFlags(0);
    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));

    r.fc.setStatusPayloadCap(12); // the U32 at offset 9 needs 13
    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL_MESSAGE((int)ArmedReading::Unknown, (int)a,
                              "a truncated arming word was read as a reading");
}

void msp_status_ex_is_never_consulted()
{
    Rig r;
    r.fc.setInavArmingFlags(kArmed); // unqualified, so the status poll runs too
    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));

    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Armed, (int)a);
    TEST_ASSERT_TRUE(r.fc.requestCount(MSP2_INAV_STATUS) > 0);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.fc.requestCount(kMspStatusEx),
                                     "MSP_STATUS_EX was sent; it truncates the word and is not allowlisted");
}

void the_reading_does_not_resume_the_status_poll()
{
    Rig r;
    r.fc.setInavArmingFlags(0);
    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());

    r.fc.resetCounts();
    for (int i = 0; i < 3; i++)
        TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP2_INAV_STATUS));

    // One request, one MSP2_INAV_STATUS -- and then none again.
    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP2_INAV_STATUS));

    r.fc.resetCounts();
    for (int i = 0; i < 3; i++)
        TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.fc.requestCount(MSP2_INAV_STATUS),
                                     "the reading resumed the status poll");
}

void an_armed_reading_does_not_withdraw_qualification()
{
    // Qualification is monotonic: ARMING_DISABLED_RC_LINK is never promoted to
    // a runtime validity gate, and the reading is not fed to qualification at
    // all.
    Rig r;
    r.fc.setInavArmingFlags(0);
    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());

    r.fc.setInavArmingFlags(kArmed);
    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Armed, (int)a);
    TEST_ASSERT_TRUE(r.adapter.qualified());
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(s.valid);
}

void a_redetection_resolves_a_pending_reading_as_unknown()
{
    Rig r;
    r.fc.setInavArmingFlags(0);
    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    r.fc.setReply(MSP2_INAV_STATUS, MspWireFc::Reply::Silent);
    r.adapter.requestArmedReading(r.now + kReadingBoundMs);
    r.step(1);

    r.adapter.redetected();
    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(r.adapter.takeArmedReading(a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
}

void an_unanswered_reading_is_asked_again_inside_its_bound_and_then_is_unknown()
{
    // Retried only while unanswered, under the MSP post-terminal retry rule,
    // and only while an attempt can start inside the bound. At the 250 ms
    // deadline with the 1 s backoff behind it, attempts start near 0, 1.25,
    // 2.5 and 3.75 s of a 4.5 s bound; one near 5 s would not.
    Rig r;
    r.fc.setInavArmingFlags(0);
    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    TEST_ASSERT_TRUE(r.adapter.qualified());
    r.fc.setReply(MSP2_INAV_STATUS, MspWireFc::Reply::Silent);
    r.fc.resetCounts();

    const uint32_t asked = r.now;
    const uint32_t bound = 4500;
    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(readArmed(r, a, 30000, bound));
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(4, r.fc.requestCount(MSP2_INAV_STATUS),
                                     "the reading was not retried inside its bound");
    TEST_ASSERT_TRUE_MESSAGE(r.now - asked <= bound + kMspDeadlineMs,
                             "the reading outlived its bound");

    for (int i = 0; i < 5000; i++)
    {
        r.step(1);
        r.adapter.takeSample(s);
        TEST_ASSERT_FALSE(r.adapter.takeArmedReading(a));
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(4, r.fc.requestCount(MSP2_INAV_STATUS),
                                     "a resolved reading was asked again");
}

void an_answer_that_reads_nothing_is_final_and_not_asked_again()
{
    // An FC that answers has answered, '!' included: the same FC
    // asked again answers the same, and asking at every boundary is a poll.
    Rig r;
    r.fc.setInavArmingFlags(0);
    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    r.fc.setReply(MSP2_INAV_STATUS, MspWireFc::Reply::Error);
    r.fc.resetCounts();

    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(readArmed(r, a, 20000, 60000));
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
    for (int i = 0; i < 5000; i++)
    {
        r.step(1);
        r.adapter.takeSample(s);
    }
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP2_INAV_STATUS));
}

void a_later_request_is_answered_by_a_transaction_of_its_own()
{
    // Taken for that request. A request made while an earlier one's
    // transaction is on the wire does not take that reply -- ARMED here, from
    // before the FC disarmed -- but one to a transaction issued after it.
    Rig r;
    r.fc.setInavArmingFlags(0);
    ControlSample s;
    TEST_ASSERT_TRUE(r.poll(s));
    r.fc.setInavArmingFlags(kArmed);
    r.fc.resetCounts();

    r.adapter.requestArmedReading(r.now + 60000);
    const uint32_t start = r.now;
    while (r.fc.requestCount(MSP2_INAV_STATUS) == 0 && r.now < start + 1000)
    {
        r.step(1);
        r.adapter.takeSample(s);
    }
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP2_INAV_STATUS));

    r.fc.setInavArmingFlags(0);
    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_TRUE(readArmed(r, a, 20000, 60000));
    TEST_ASSERT_EQUAL_MESSAGE((int)ArmedReading::Disarmed, (int)a,
                              "a later request took the reading taken for an earlier one");
    TEST_ASSERT_EQUAL_UINT32(2, r.fc.requestCount(MSP2_INAV_STATUS));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_disarmed_fc_with_a_clear_rc_link_guard_qualifies_at_once);
    RUN_TEST(the_rc_sample_concurrent_with_the_qualifying_status_is_the_baseline);
    RUN_TEST(an_asserted_rc_link_guard_does_not_qualify);
    RUN_TEST(an_fc_that_rebooted_armed_cannot_qualify_until_it_disarms);
    RUN_TEST(arming_after_qualification_does_not_withdraw_it);
    RUN_TEST(status_polling_stops_once_the_input_is_qualified);
    RUN_TEST(the_status_request_goes_out_as_v2_native);
    RUN_TEST(a_status_the_fc_will_not_answer_leaves_the_input_unqualified);
    RUN_TEST(a_gap_in_the_channel_stream_advances_the_epoch);
    RUN_TEST(a_redetected_fc_polls_status_again_and_starts_unqualified);
    RUN_TEST(armed_is_bit_two_of_the_full_arming_word);
    RUN_TEST(a_status_too_short_to_carry_the_word_yields_unknown);
    RUN_TEST(msp_status_ex_is_never_consulted);
    RUN_TEST(the_reading_does_not_resume_the_status_poll);
    RUN_TEST(an_armed_reading_does_not_withdraw_qualification);
    RUN_TEST(a_redetection_resolves_a_pending_reading_as_unknown);
    RUN_TEST(an_unanswered_reading_is_asked_again_inside_its_bound_and_then_is_unknown);
    RUN_TEST(an_answer_that_reads_nothing_is_final_and_not_asked_again);
    RUN_TEST(a_later_request_is_answered_by_a_transaction_of_its_own);
    return UNITY_END();
}
