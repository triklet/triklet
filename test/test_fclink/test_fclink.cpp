// Identification over MSP, the version floor, the capability probe, the
// post-identification outcomes, continuity loss, the 2.0 s identification
// deadline, and which adapter ends up polling.

#include <unity.h>

#include "ControlPolicy.h"
#include "FcLink.h"
#include "MspDeadline.h"
#include "MspWireFc.h"
#include "OwnSources.h"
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

struct Rig
{
    MspWireFc fc;
    MspClient msp;
    BetaflightControlPoll bfPoll;
    InavControlPoll inavPoll;
    FcLink link;
    uint32_t now;

    explicit Rig(uint32_t deadlineMs = kMspDeadlineMs)
        : fc(), msp(deadlineMs), bfPoll(msp, 100), inavPoll(msp, 100),
          link(msp, 100, kStandaloneFcFloors, bfPoll, inavPoll), now(0) {}

    void run(uint32_t until, uint32_t dt = 1)
    {
        ControlSample s;
        while (now < until)
        {
            now += dt;
            link.update(now);
            link.takeSample(s);
        }
    }

    bool runForSample(ControlSample &s, uint32_t budget = 4000)
    {
        for (uint32_t i = 0; i < budget; i++)
        {
            now += 1;
            link.update(now);
            if (link.takeSample(s))
                return true;
        }
        return false;
    }
};

} // namespace

void a_supported_betaflight_identifies_and_polls_its_own_adapter()
{
    Rig r;
    r.fc.beBetaflight(25, 12, 5);

    r.run(400);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_EQUAL(FcVariant::Betaflight, r.link.variant());
    TEST_ASSERT_TRUE(r.fc.requestCount(MSP_FAILSAFE_CONFIG) > 0);
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP2_INAV_STATUS));
}

void a_supported_inav_identifies_and_polls_its_own_adapter()
{
    // 9.0.0 too: the supported INAV range has no upper bound.
    const uint8_t versions[][3] = {{8, 0, 1}, {9, 0, 0}};
    for (const auto &v : versions)
    {
        Rig r;
        r.fc.beInav(v[0], v[1], v[2]);
        r.fc.setInavArmingFlags(0);

        r.run(400);
        TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
        TEST_ASSERT_EQUAL(FcVariant::Inav, r.link.variant());
        TEST_ASSERT_TRUE(r.fc.requestCount(MSP2_INAV_STATUS) > 0);
        TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_FAILSAFE_CONFIG));
    }
}

void the_api_major_is_the_second_byte_of_the_reply()
{
    // MSP_PROTOCOL_VERSION leads the payload, so a decoder reading byte 0 gets
    // the protocol version and calls it the API major.
    Rig r;
    r.fc.setApiVersion(1, 47); // a fixture value, read back; not a platform fact
    r.run(400);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_EQUAL_UINT8(1, r.link.apiMajor());
    TEST_ASSERT_EQUAL_UINT8(47, r.link.apiMinor());
}

void an_unsupported_variant_polls_nothing_at_all()
{
    Rig r;
    r.fc.beVariant("XXXX", 25, 12, 5);

    r.run(1000);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVariant, r.link.state());
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());
    TEST_ASSERT_FALSE(r.link.osdBackendEnabled());
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RC));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_STATUS));
}

void a_build_below_the_floor_polls_nothing_at_all()
{
    Rig r;
    r.fc.beBetaflight(25, 12, 4);

    r.run(1000);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, r.link.state());
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RC));
}

void the_capability_probe_runs_only_after_the_version_floor()
{
    Rig r;
    r.fc.beInav(7, 1, 2); // below the floor, and a build whose probe would answer

    r.run(1000);
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP2_INAV_CUSTOM_OSD_ELEMENTS));
    TEST_ASSERT_FALSE(r.link.osdCapable());
}

void an_inav_with_the_programming_framework_is_osd_capable()
{
    Rig r;
    r.fc.beInav(8, 0, 1);
    r.fc.setInavArmingFlags(0);

    r.run(400);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP2_INAV_CUSTOM_OSD_ELEMENTS));
    TEST_ASSERT_TRUE(r.link.osdCapable());
    TEST_ASSERT_TRUE(r.link.osdBackendEnabled());
}

void an_inav_that_refuses_the_probe_keeps_control_and_loses_the_osd()
{
    // The telemetry-disabled compatibility state: camera control stays active,
    // and of the OSD backend's three terms, platform OSD capability is the one
    // that is false.
    Rig r;
    r.fc.beInav(8, 0, 1);
    r.fc.setInavArmingFlags(0);
    r.fc.setReply(MSP2_INAV_CUSTOM_OSD_ELEMENTS, MspWireFc::Reply::Error);

    // A refused probe is a terminal outcome, so the MSP post-terminal backoff
    // sits between it and the first status poll.
    r.run(2500);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_FALSE(r.link.osdCapable());
    TEST_ASSERT_FALSE(r.link.osdBackendEnabled());
    TEST_ASSERT_TRUE(r.link.cameraControlPermitted());
}

void betaflight_is_osd_capable_without_being_probed()
{
    Rig r;
    r.fc.beBetaflight(25, 12, 5);

    r.run(400);
    TEST_ASSERT_TRUE(r.link.osdCapable());
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP2_INAV_CUSTOM_OSD_ELEMENTS));
}

void camera_control_waits_for_qualification_as_well_as_identification()
{
    Rig r;
    r.fc.beBetaflight(25, 12, 5);
    r.fc.setRxFailsafeAsserted(true);

    r.run(1000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_FALSE(r.link.qualified());
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());

    r.fc.setRxFailsafeAsserted(false);
    r.run(1400);
    TEST_ASSERT_TRUE(r.link.cameraControlPermitted());
}

void an_fc_that_never_answers_is_not_identified_at_two_seconds()
{
    Rig r;
    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);

    r.run(1900, 5);
    TEST_ASSERT_EQUAL(FcState::Identifying, r.link.state());

    r.run(2400, 5);
    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());
}

void an_fc_that_starts_answering_is_identified_with_no_user_action()
{
    Rig r;
    r.fc.setReply(MSP_FC_VARIANT, MspWireFc::Reply::Silent);

    r.run(4000, 5);
    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());

    r.fc.setReply(MSP_FC_VARIANT, MspWireFc::Reply::Answer);
    r.run(9000, 5);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
}

void fewer_timeouts_than_the_threshold_keep_the_association()
{
    // The threshold is 2, not 3: in timed FC reboots Betaflight is back inside
    // 2.6 s, and a third attempt never finds it silent. Still a literal: a
    // test that stages "one below the constant" agrees with whatever the
    // constant becomes, which is no evidence at all.
    TEST_ASSERT_EQUAL_UINT8(2, FcLink::kContinuityTimeouts);

    Rig r;
    r.fc.beBetaflight(25, 12, 5);

    ControlSample s;
    while (!r.link.qualified() && r.now < 3000)
        r.runForSample(s, 200);
    TEST_ASSERT_TRUE(r.link.qualified());

    // Staged against the counter rather than the clock, so the test does not
    // silently re-derive the MSP deadline and backoff either.
    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);

    for (uint8_t want = 1; want <= 1; want++)
    {
        while (r.msp.consecutiveTimeouts() < want && r.now < 60000)
            r.run(r.now + 50, 5);
        TEST_ASSERT_EQUAL_UINT8(want, r.msp.consecutiveTimeouts());
        TEST_ASSERT_EQUAL_UINT32(0, r.link.continuityLosses());
        TEST_ASSERT_TRUE(r.link.qualified());
    }

    while (r.msp.consecutiveTimeouts() < 2 && r.now < 60000)
        r.run(r.now + 50, 5);
    r.run(r.now + 100, 5);
    TEST_ASSERT_EQUAL_UINT32(1, r.link.continuityLosses());
    TEST_ASSERT_FALSE(r.link.qualified());
}

void a_continuity_loss_re_enters_identification_rather_than_declaring_it_failed()
{
    Rig r;
    r.fc.beBetaflight(25, 12, 5);

    ControlSample s;
    while (!r.link.qualified() && r.now < 3000)
        r.runForSample(s, 200);
    TEST_ASSERT_TRUE(r.link.qualified());

    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);
    while (r.link.continuityLosses() == 0 && r.now < 60000)
        r.run(r.now + 50, 5);
    TEST_ASSERT_EQUAL_UINT32(1, r.link.continuityLosses());

    // Continuity loss and the identification deadline are separate predicates
    // on separate clocks. Reaching the threshold discards the backend and
    // restarts identification; it does not by itself declare the FC
    // unidentifiable.
    TEST_ASSERT_EQUAL(FcState::Identifying, r.link.state());

    // NotIdentified arrives only if the restarted identification then fails to
    // complete in its own window, which is a second condition and not a
    // relabelling.
    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_FC_VARIANT, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_FC_VERSION, MspWireFc::Reply::Silent);
    r.run(r.now + 8000, 5);
    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());
}

void recovery_emits_no_edge_with_the_control_unmoved()
{
    // Driven through the real policy rather than inferred from the epoch: across
    // the outage the switch never moves, so the camera must not see a press at
    // any point -- not at the first baseline, and not at the re-baseline that
    // recovery arrives as.
    MspWireFc fc;
    MspClient msp(kMspDeadlineMs);

    ControlPolicy policy;
    BetaflightControlPoll bfPoll(msp, 100);
    InavControlPoll inavPoll(msp, 100);
    FcLink link(msp, 100, kStandaloneFcFloors, bfPoll, inavPoll);
    fc.beBetaflight(25, 12, 5);

    const uint16_t held[8] = {1500, 1500, 1500, 1500, 1900, 1500, 1500, 1500};
    fc.setRc(held, 8);

    uint32_t now = 0;
    ControlSample s;
    bool settled = false;
    uint32_t presses = 0;

    for (uint32_t i = 0; i < 6000; i++)
    {
        now += 5;
        link.update(now);

        if (i == 600)
        {
            fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
            fc.setReply(MSP_RC, MspWireFc::Reply::Silent);
        }
        if (link.continuityLosses() == 1 && fc.requestCount(MSP_API_VERSION) > 0)
        {
            fc.setReply(MSP_STATUS, MspWireFc::Reply::Answer);
            fc.setReply(MSP_RC, MspWireFc::Reply::Answer);
        }

        if (!link.takeSample(s))
            continue;

        if (policy.update(s, now).kind == ControlEventKind::Press)
            presses++;
        if (s.valid)
            settled = true;
    }

    TEST_ASSERT_TRUE(settled);
    TEST_ASSERT_EQUAL_UINT32(1, link.continuityLosses());
    TEST_ASSERT_TRUE(link.qualified());
    TEST_ASSERT_TRUE_MESSAGE(policy.active(), "the held switch was not reconciled as active");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, presses,
                                     "a re-baseline across the outage generated a press");
}

// ---- whether current RC data is held, for NO RC DATA ------------------------

// Provenance, not qualification: false before the first valid sample, true
// while valid samples keep arriving, false again ten poll periods after the
// last one -- with qualified() still true, because that never withdraws.
void rc_is_current_only_within_ten_polls_of_a_valid_sample()
{
    Rig r;
    r.fc.beBetaflight(25, 12, 5);
    TEST_ASSERT_FALSE(r.link.rcCurrent(r.now));

    ControlSample s;
    bool valid = false;
    for (int i = 0; i < 60 && !valid; i++)
    {
        TEST_ASSERT_TRUE(r.runForSample(s));
        valid = s.valid;
    }
    TEST_ASSERT_TRUE_MESSAGE(valid, "the fake FC never produced a valid sample");
    TEST_ASSERT_TRUE(r.link.qualified());
    TEST_ASSERT_TRUE(r.link.rcCurrent(r.now));

    // The stream stops: nothing is pumped, the clock alone moves.
    const uint32_t boundMs = FcLink::kRcCurrentPolls * 100;
    TEST_ASSERT_TRUE(r.link.rcCurrent(r.now + boundMs - 1));
    TEST_ASSERT_FALSE(r.link.rcCurrent(r.now + boundMs));
    TEST_ASSERT_TRUE_MESSAGE(r.link.qualified(), "qualification withdrew; it never does");
}

// ---- the Setup request's armed reading through the link ---------------------

namespace
{

bool readArmed(Rig &r, ArmedReading &out, uint32_t budget = 6000)
{
    r.link.requestArmedReading(r.now + kReadingBoundMs);
    for (uint32_t i = 0; i < budget; i++)
    {
        r.now += 1;
        r.link.update(r.now);
        ControlSample s;
        r.link.takeSample(s);
        if (r.link.takeArmedReading(out))
            return true;
    }
    return false;
}

} // namespace

void an_unidentified_fc_yields_an_unknown_reading_at_once()
{
    // The arming rule's no-FC-identified case, decided the moment it is asked
    // rather than discovered by the outer bound on the request's validation.
    Rig r;
    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);
    r.run(500);
    TEST_ASSERT_EQUAL(FcState::Identifying, r.link.state());

    r.link.requestArmedReading(r.now + kReadingBoundMs);
    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(r.link.takeArmedReading(a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
    TEST_ASSERT_FALSE_MESSAGE(r.link.takeArmedReading(a), "one request produced two readings");

    // No adapter was asked, so no status went out for it.
    r.run(r.now + 3000);
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_STATUS));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP2_INAV_STATUS));
}

void the_reading_goes_through_whichever_adapter_identified()
{
    Rig bf;
    bf.fc.beBetaflight(25, 12, 5);
    const uint8_t boxes[] = {3, 0};
    bf.fc.setBoxIds(boxes, 2);
    bf.fc.setBfFlightModeFlags(1UL << 1);
    bf.run(3000);
    TEST_ASSERT_EQUAL(FcState::Supported, bf.link.state());

    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_TRUE(readArmed(bf, a));
    TEST_ASSERT_EQUAL_MESSAGE((int)ArmedReading::Armed, (int)a,
                              "Betaflight's ARM bit was not read at the position MSP_BOXIDS gave");

    Rig inav;
    inav.fc.beInav(8, 0, 1);
    inav.fc.setInavArmingFlags(0);
    inav.run(3000);
    TEST_ASSERT_EQUAL(FcState::Supported, inav.link.state());

    TEST_ASSERT_TRUE(readArmed(inav, a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Disarmed, (int)a);
    TEST_ASSERT_EQUAL_UINT32(0, inav.fc.requestCount(MSP_BOXIDS));
}

void a_reading_the_fc_stops_answering_is_unknown_not_pending()
{
    Rig r;
    r.fc.beBetaflight(25, 12, 5);
    r.run(3000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());

    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);

    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE_MESSAGE(readArmed(r, a, 20000),
                             "a reading the FC never answered was left pending");
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
}

void a_reading_owed_before_identification_does_not_answer_a_later_request()
{
    // Taken for that request. The UNKNOWN an unidentified request was
    // owed, left untaken, is not what the next request reads.
    Rig r;
    r.fc.beBetaflight(25, 12, 5);
    const uint8_t boxes[] = {3, 0};
    r.fc.setBoxIds(boxes, 2);
    r.fc.setBfFlightModeFlags(1UL << 1);
    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);
    r.run(500);
    r.link.requestArmedReading(r.now + kReadingBoundMs);

    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Answer);
    r.run(r.now + 20000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());

    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL_MESSAGE((int)ArmedReading::Armed, (int)a,
                              "a later request took the UNKNOWN an unidentified one was owed");
}

void a_reading_resolved_by_redetection_does_not_answer_the_next_fcs_request()
{
    // A reading outstanding when the association drops resolves UNKNOWN in the
    // adapter that asked. If the FC comes back as the other platform, that
    // UNKNOWN is not what its first request reads.
    Rig r;
    r.fc.beBetaflight(25, 12, 5);
    r.run(3000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());

    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);
    r.link.requestArmedReading(r.now + 60000);
    const uint32_t losses = r.link.continuityLosses();
    for (uint32_t i = 0; i < 30000 && r.link.continuityLosses() == losses; i++)
    {
        r.run(r.now + 1);
    }
    TEST_ASSERT_TRUE(r.link.continuityLosses() > losses);

    r.fc.beInav(8, 0, 1);
    r.fc.setInavArmingFlags(0);
    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Answer);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Answer);
    r.run(r.now + 20000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_EQUAL(FcVariant::Inav, r.link.variant());

    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_TRUE(readArmed(r, a));
    TEST_ASSERT_EQUAL_MESSAGE((int)ArmedReading::Disarmed, (int)a,
                              "INAV's first request took the UNKNOWN Betaflight's adapter held");
}

void a_reboot_into_an_identical_identity_is_still_detected()
{
    // The whole point of continuity-loss detection: nothing in the three
    // identification answers changes across a reboot into the same build, so
    // the identity is deliberately left alone.
    Rig r;
    r.fc.beBetaflight(25, 12, 5);

    ControlSample s;
    while (!r.link.qualified() && r.now < 3000)
        r.runForSample(s, 200);
    TEST_ASSERT_TRUE(r.link.qualified());
    const uint32_t epoch = s.epoch;

    // The FC reboots, so its UART is down long enough to lose several
    // transactions in a row. The silence ends at the first detection: this
    // double stays alive for identification, so silence left standing simply
    // cycles detection again (the threshold of 2 fits two cycles in the window
    // where 3 would fit one) -- re-detection under sustained silence is the
    // neighbouring tests' subject, not this one's.
    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);
    while (r.link.continuityLosses() == 0 && r.now < 60000)
        r.run(r.now + 50, 5);
    TEST_ASSERT_EQUAL_UINT32(1, r.link.continuityLosses());
    TEST_ASSERT_FALSE(r.link.qualified());

    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Answer);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Answer);
    // Staged on observables, not the clock: the guard pulse can only qualify
    // an adapter that is already watching, so wait out re-identification (the
    // post-terminal backoff paces its first ask) before pulsing.
    while (r.link.state() != FcState::Supported && r.now < 60000)
        r.run(r.now + 50, 5);
    r.fc.setRxFailsafeAsserted(true);
    r.run(r.now + 500, 5);
    r.fc.setRxFailsafeAsserted(false);
    while (!r.link.qualified() && r.now < 60000)
        r.run(r.now + 50, 5);

    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_TRUE(r.link.qualified());
    TEST_ASSERT_TRUE(r.runForSample(s));
    TEST_ASSERT_TRUE(s.epoch > epoch);
}

void a_restart_withdraws_the_capability_answer_before_re_probing()
{
    // The OSD backend's terms are each false until positively established, so
    // the probe result cannot carry across a restart -- the build that comes
    // back may not be the build that answered.
    Rig r;
    r.fc.beInav(8, 0, 1);
    r.fc.setInavArmingFlags(0);

    r.run(600);
    TEST_ASSERT_TRUE(r.link.osdCapable());

    r.fc.setReply(MSP2_INAV_STATUS, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);
    r.run(r.now + 12000, 5);

    TEST_ASSERT_EQUAL_UINT32(1, r.link.continuityLosses());
    TEST_ASSERT_FALSE(r.link.osdCapable());
}

void an_unsupported_build_is_asked_again_without_user_action()
{
    // The unsupported-FC recheck interval of 5.0 s is product policy, so it is
    // written here as a literal. Staging against the constant would agree with
    // whatever the constant became, and what the interval exists to hold is
    // exactly that a change to MSP retry timing cannot move it.
    TEST_ASSERT_EQUAL_UINT32(5000, FcLink::kUnsupportedRecheckMs);

    Rig r;
    r.fc.beBetaflight(25, 12, 4);

    r.run(1000);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, r.link.state());
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());

    // Reflashed with the bridge left powered, which is the recheck's whole
    // case.
    r.fc.beBetaflight(25, 12, 5);

    // Still rejected well past the 1.0 s MSP post-terminal retry: that retries
    // a sequence that could not complete, the recheck re-asks one that was
    // answered and refused, and the two cadences are not the same.
    r.run(r.now + 3500, 5);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, r.link.state());

    r.run(r.now + 3000, 5);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
}

void a_reply_too_short_to_decode_restarts_the_sequence()
{
    // One policy for anything that is not an answer (the three identification
    // answers must describe one FC). A re-ask would keep asking MSP_FC_VARIANT
    // with MSP_API_VERSION asked once; a restart asks MSP_API_VERSION again and
    // never reaches MSP_FC_VERSION, and the 2.0 s identification deadline
    // expires on the whole.
    Rig r;
    r.fc.setVariantLength(2);

    r.run(3000, 5);
    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());
    TEST_ASSERT_TRUE_MESSAGE(r.fc.requestCount(MSP_API_VERSION) >= 2,
                             "a malformed variant reply was re-asked instead of restarting");
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_FC_VERSION));

    r.fc.setVariantLength(4);
    r.run(9000, 5);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
}

// ---- identification partial, late or failing, over the wire ---------------
// (a completely silent FC is above)

void a_partially_answering_fc_expires_on_completion_not_silence()
{
    // MSP_API_VERSION answers, MSP_FC_VARIANT never does. The FC *is*
    // responding, so a no-response timer would never fire, and every one of
    // those answers is a live reply that must leave the identification
    // deadline unmoved.
    // A short MSP deadline fits several attempts inside the 2.0 s.
    Rig r(100);
    r.fc.setReply(MSP_FC_VARIANT, MspWireFc::Reply::Silent);

    r.run(1); // the first request goes out, starting the identification clock
    r.run(1 + 1999);
    TEST_ASSERT_TRUE_MESSAGE(r.fc.requestCount(MSP_API_VERSION) >= 2,
                             "the FC did not answer often enough for this test to mean anything");
    TEST_ASSERT_EQUAL(FcState::Identifying, r.link.state());

    r.run(1 + 2000);
    TEST_ASSERT_EQUAL_MESSAGE(FcState::NotIdentified, r.link.state(),
                              "individual replies pushed the identification deadline out");
}

void recovery_resolves_an_unsupported_build_too()
{
    // NotIdentified exits on any post-identification outcome, not only on a
    // supported FC.
    Rig r;
    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);
    r.run(3000, 5);
    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());

    r.fc.beInav(7, 9, 9);
    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Answer);
    r.run(9000, 5);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, r.link.state());
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());
}

void retries_keep_going_under_the_post_terminal_backoff()
{
    // Sustained failure. Each attempt costs one deadline and then the 1.0 s
    // MSP post-terminal backoff: 1.25 s, so 30 s holds 24 attempts -- not the
    // 120 a retry at each deadline would make, and not zero.
    TEST_ASSERT_EQUAL_UINT32(250, kMspDeadlineMs);

    Rig r;
    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);
    r.run(30000, 5);

    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());
    const uint32_t attempts = r.fc.requestCount(MSP_API_VERSION);
    TEST_ASSERT_TRUE_MESSAGE(attempts >= 20, "the retry loop stopped retrying");
    TEST_ASSERT_TRUE_MESSAGE(attempts <= 26, "the retry interval was not honoured");
}

namespace
{

struct OwnSourcesRig : OwnSourcesLink
{
    OwnSourcesRig()
        : OwnSourcesLink(kMspDeadlineMs) {}

    void run(uint32_t until)
    {
        while (now < until)
            step();
    }
};

} // namespace

void with_its_own_sources_betaflight_is_identified_and_never_polled()
{
    OwnSourcesRig r;
    r.fc.beBetaflight(25, 12, 5);

    r.run(3000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_TRUE(r.link.osdBackendEnabled());
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_BOXIDS));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_FAILSAFE_CONFIG));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_STATUS));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RC));
}

void with_its_own_sources_inav_is_probed_and_never_polled()
{
    OwnSourcesRig r;
    r.fc.beInav(9, 0, 0);

    r.run(3000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP2_INAV_CUSTOM_OSD_ELEMENTS));
    TEST_ASSERT_TRUE(r.link.osdBackendEnabled());
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP2_INAV_STATUS));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RC));
}

void with_its_own_sources_the_input_decides_control_once_identified()
{
    OwnSourcesRig r;
    r.fc.beBetaflight(25, 12, 5);
    r.input.isQualified = true;
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());

    r.run(1000);
    TEST_ASSERT_TRUE(r.link.cameraControlPermitted());

    r.input.isQualified = false;
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());
}

void with_its_own_sources_samples_come_from_the_input_once_identified()
{
    OwnSourcesRig r;
    r.fc.beBetaflight(25, 12, 5);
    r.input.next.valid = true;
    r.input.next.count = 8;
    r.input.next.values[4] = 1900;
    r.input.pending = true;

    ControlSample s;
    TEST_ASSERT_FALSE(r.link.takeSample(s));

    r.run(1000);
    TEST_ASSERT_TRUE(r.link.takeSample(s));
    TEST_ASSERT_EQUAL_UINT16(1900, s.values[4]);
    TEST_ASSERT_TRUE(r.link.rcCurrent(r.now));
    TEST_ASSERT_FALSE(r.link.takeSample(s));
}

void with_its_own_sources_an_osd_write_goes_with_no_poll()
{
    OwnSourcesRig r;
    r.fc.beBetaflight(25, 12, 5);
    r.run(1000);

    TEST_ASSERT_TRUE(r.link.submitOsdText(0, "REC"));
    r.run(r.now + 100);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.bfMessageWrites(0));
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP2_SET_TEXT));
}

void with_its_own_sources_the_reading_comes_from_the_authority()
{
    OwnSourcesRig r;
    r.fc.beBetaflight(25, 12, 5);
    r.run(1000);

    r.link.requestArmedReading(r.now + kReadingBoundMs);
    TEST_ASSERT_EQUAL_UINT32(1, r.armed.requests);
    TEST_ASSERT_EQUAL_UINT32(r.now + kReadingBoundMs, r.armed.deadline);

    ArmedReading a = ArmedReading::Unknown;
    TEST_ASSERT_FALSE(r.link.takeArmedReading(a));
    r.armed.result = ArmedReading::Disarmed;
    r.armed.ready = true;
    TEST_ASSERT_TRUE(r.link.takeArmedReading(a));
    TEST_ASSERT_EQUAL(ArmedReading::Disarmed, a);
}

void with_its_own_sources_an_unidentified_fc_is_unknown_without_asking()
{
    OwnSourcesRig r;
    r.link.requestArmedReading(kReadingBoundMs);
    TEST_ASSERT_EQUAL_UINT32(0, r.armed.requests);

    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(r.link.takeArmedReading(a));
    TEST_ASSERT_EQUAL(ArmedReading::Unknown, a);
}

void an_absent_fc_drops_the_association_and_is_identified_again()
{
    OwnSourcesRig r;
    r.fc.beBetaflight(25, 12, 5);
    r.run(1000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());

    r.link.fcAbsent();
    TEST_ASSERT_EQUAL(FcState::Identifying, r.link.state());
    TEST_ASSERT_EQUAL_UINT32(1, r.link.continuityLosses());

    // Only an association drops: while identifying, absence changes nothing.
    r.link.fcAbsent();
    TEST_ASSERT_EQUAL_UINT32(1, r.link.continuityLosses());

    r.run(r.now + 1000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
}

void with_its_own_sources_timed_out_writes_keep_the_association()
{
    OwnSourcesRig r;
    r.fc.beBetaflight(25, 12, 5);
    r.run(1000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());

    r.fc.setReply(MSP2_SET_TEXT, MspWireFc::Reply::Silent);
    for (uint8_t i = 0; i < 4; i++)
    {
        TEST_ASSERT_TRUE(r.link.submitOsdText(0, "REC"));
        const uint32_t sent = r.fc.requestCount(MSP2_SET_TEXT);
        while (r.fc.requestCount(MSP2_SET_TEXT) == sent && r.now < 60000)
            r.run(r.now + 10);
        r.run(r.now + 2 * kMspDeadlineMs);
        OsdWriteOutcome o;
        TEST_ASSERT_TRUE(r.link.takeOsdWriteOutcome(o));
        TEST_ASSERT_EQUAL(OsdWriteOutcome::TimedOut, o);
    }
    TEST_ASSERT_TRUE(r.msp.consecutiveTimeouts() >= FcLink::kContinuityTimeouts);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_EQUAL_UINT32(0, r.link.continuityLosses());
    TEST_ASSERT_TRUE(r.link.osdBackendEnabled());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_supported_betaflight_identifies_and_polls_its_own_adapter);
    RUN_TEST(a_supported_inav_identifies_and_polls_its_own_adapter);
    RUN_TEST(the_api_major_is_the_second_byte_of_the_reply);
    RUN_TEST(an_unsupported_variant_polls_nothing_at_all);
    RUN_TEST(a_build_below_the_floor_polls_nothing_at_all);
    RUN_TEST(the_capability_probe_runs_only_after_the_version_floor);
    RUN_TEST(an_inav_with_the_programming_framework_is_osd_capable);
    RUN_TEST(an_inav_that_refuses_the_probe_keeps_control_and_loses_the_osd);
    RUN_TEST(betaflight_is_osd_capable_without_being_probed);
    RUN_TEST(camera_control_waits_for_qualification_as_well_as_identification);
    RUN_TEST(an_fc_that_never_answers_is_not_identified_at_two_seconds);
    RUN_TEST(an_fc_that_starts_answering_is_identified_with_no_user_action);
    RUN_TEST(a_partially_answering_fc_expires_on_completion_not_silence);
    RUN_TEST(recovery_resolves_an_unsupported_build_too);
    RUN_TEST(retries_keep_going_under_the_post_terminal_backoff);
    RUN_TEST(fewer_timeouts_than_the_threshold_keep_the_association);
    RUN_TEST(a_continuity_loss_re_enters_identification_rather_than_declaring_it_failed);
    RUN_TEST(recovery_emits_no_edge_with_the_control_unmoved);
    RUN_TEST(a_reboot_into_an_identical_identity_is_still_detected);
    RUN_TEST(a_restart_withdraws_the_capability_answer_before_re_probing);
    RUN_TEST(an_unsupported_build_is_asked_again_without_user_action);
    RUN_TEST(a_reply_too_short_to_decode_restarts_the_sequence);
    RUN_TEST(rc_is_current_only_within_ten_polls_of_a_valid_sample);
    RUN_TEST(an_unidentified_fc_yields_an_unknown_reading_at_once);
    RUN_TEST(the_reading_goes_through_whichever_adapter_identified);
    RUN_TEST(a_reading_the_fc_stops_answering_is_unknown_not_pending);
    RUN_TEST(a_reading_owed_before_identification_does_not_answer_a_later_request);
    RUN_TEST(a_reading_resolved_by_redetection_does_not_answer_the_next_fcs_request);
    RUN_TEST(with_its_own_sources_betaflight_is_identified_and_never_polled);
    RUN_TEST(with_its_own_sources_inav_is_probed_and_never_polled);
    RUN_TEST(with_its_own_sources_the_input_decides_control_once_identified);
    RUN_TEST(with_its_own_sources_samples_come_from_the_input_once_identified);
    RUN_TEST(with_its_own_sources_an_osd_write_goes_with_no_poll);
    RUN_TEST(with_its_own_sources_the_reading_comes_from_the_authority);
    RUN_TEST(with_its_own_sources_an_unidentified_fc_is_unknown_without_asking);
    RUN_TEST(with_its_own_sources_timed_out_writes_keep_the_association);
    RUN_TEST(an_absent_fc_drops_the_association_and_is_identified_again);
    return UNITY_END();
}
