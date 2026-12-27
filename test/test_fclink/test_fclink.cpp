#include <unity.h>

#include "ControlPolicy.h"
#include "FcExchange.h"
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

    uint32_t run(uint32_t until, uint32_t dt = 1)
    {
        uint32_t valid = 0;
        ControlSample s;
        while (now < until)
        {
            now += dt;
            link.update(now);
            if (link.takeSample(s) && s.valid)
                valid++;
        }
        return valid;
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
    Rig r;
    r.fc.setApiVersion(1, 47);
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

void an_unsupported_build_still_drains_the_wire_for_other_protocols()
{
    struct Counter : MspOutOfFrameSink
    {
        uint32_t bytes = 0;
        void feed(uint8_t) override { bytes++; }
    } sink;

    Rig r;
    r.msp.setOutOfFrameSink(&sink);
    r.fc.beBetaflight(25, 12, 4);
    r.run(1000);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, r.link.state());
    const uint32_t asked = r.fc.requestCount(MSP_API_VERSION);

    const uint8_t stray[] = {0xA5, 0x01, 0x02, 0x03};
    mspWire.push(stray, sizeof(stray));
    r.run(r.now + 50);

    TEST_ASSERT_EQUAL_UINT32(sizeof(stray), sink.bytes);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, r.link.state());
    TEST_ASSERT_EQUAL_UINT32(asked, r.fc.requestCount(MSP_API_VERSION));
}

void the_capability_probe_runs_only_after_the_version_floor()
{
    Rig r;
    r.fc.beInav(7, 1, 2);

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
    Rig r;
    r.fc.beInav(8, 0, 1);
    r.fc.setInavArmingFlags(0);
    r.fc.setReply(MSP2_INAV_CUSTOM_OSD_ELEMENTS, MspWireFc::Reply::Error);

    r.run(2500);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_FALSE(r.link.osdCapable());
    TEST_ASSERT_FALSE(r.link.osdBackendEnabled());
    TEST_ASSERT_TRUE(r.link.cameraControlPermitted());

    r.run(r.now + 3 * FcExchange::kRetryMs, 5);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP2_INAV_CUSTOM_OSD_ELEMENTS));
    TEST_ASSERT_FALSE(r.link.osdCapable());
}

void an_unanswered_probe_is_asked_again_and_settles_on_the_answer()
{
    const MspWireFc::Reply lost[] = {MspWireFc::Reply::Silent, MspWireFc::Reply::Unsendable};
    for (const MspWireFc::Reply mode : lost)
    {
        Rig r;
        r.fc.beInav(8, 0, 1);
        r.fc.setInavArmingFlags(0);
        r.fc.setReply(MSP2_INAV_CUSTOM_OSD_ELEMENTS, mode);

        r.run(2000, 5);
        TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
        TEST_ASSERT_FALSE(r.link.osdCapable());
        TEST_ASSERT_TRUE(r.link.cameraControlPermitted());

        r.fc.setReply(MSP2_INAV_CUSTOM_OSD_ELEMENTS, MspWireFc::Reply::Answer);
        r.run(r.now + FcExchange::kRetryMs, 5);
        TEST_ASSERT_TRUE(r.link.osdCapable());
        TEST_ASSERT_TRUE(r.link.osdBackendEnabled());
        TEST_ASSERT_EQUAL_UINT32(0, r.link.continuityLosses());
    }
}

void the_poll_keeps_its_share_while_the_probe_goes_unanswered()
{
    TEST_ASSERT_EQUAL_UINT32(5000, FcExchange::kRetryMs);

    Rig r;
    r.fc.beInav(8, 0, 1);
    r.fc.setInavArmingFlags(0);
    r.fc.setReply(MSP2_INAV_CUSTOM_OSD_ELEMENTS, MspWireFc::Reply::Silent);
    r.run(1500, 5);
    r.fc.resetCounts();

    const uint32_t samples = r.run(31500, 5);

    const uint32_t probes = r.fc.requestCount(MSP2_INAV_CUSTOM_OSD_ELEMENTS);
    TEST_ASSERT_TRUE_MESSAGE(probes >= 4, "the probe was not asked again");
    TEST_ASSERT_TRUE_MESSAGE(probes <= 7, "the retry interval was not honoured");
    TEST_ASSERT_TRUE_MESSAGE(samples >= 180, "the probe retries starved the poll");
    TEST_ASSERT_EQUAL_UINT32(0, r.link.continuityLosses());
    TEST_ASSERT_FALSE(r.link.osdCapable());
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
    TEST_ASSERT_EQUAL_UINT8(2, FcLink::kContinuityTimeouts);

    Rig r;
    r.fc.beBetaflight(25, 12, 5);

    ControlSample s;
    while (!r.link.qualified() && r.now < 3000)
        r.runForSample(s, 200);
    TEST_ASSERT_TRUE(r.link.qualified());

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

    TEST_ASSERT_EQUAL(FcState::Identifying, r.link.state());

    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_FC_VARIANT, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_FC_VERSION, MspWireFc::Reply::Silent);
    r.run(r.now + 8000, 5);
    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());
}

void recovery_emits_no_edge_with_the_control_unmoved()
{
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

    const uint32_t boundMs = FcLink::kRcCurrentPolls * 100;
    TEST_ASSERT_TRUE(r.link.rcCurrent(r.now + boundMs - 1));
    TEST_ASSERT_FALSE(r.link.rcCurrent(r.now + boundMs));
    TEST_ASSERT_TRUE_MESSAGE(r.link.qualified(), "qualification withdrew; it never does");
}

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
    Rig r;
    r.fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);
    r.run(500);
    TEST_ASSERT_EQUAL(FcState::Identifying, r.link.state());

    r.link.requestArmedReading(r.now + kReadingBoundMs);
    ArmedReading a = ArmedReading::Disarmed;
    TEST_ASSERT_TRUE(r.link.takeArmedReading(a));
    TEST_ASSERT_EQUAL((int)ArmedReading::Unknown, (int)a);
    TEST_ASSERT_FALSE_MESSAGE(r.link.takeArmedReading(a), "one request produced two readings");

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
    Rig r;
    r.fc.beBetaflight(25, 12, 5);

    ControlSample s;
    while (!r.link.qualified() && r.now < 3000)
        r.runForSample(s, 200);
    TEST_ASSERT_TRUE(r.link.qualified());
    const uint32_t epoch = s.epoch;

    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);
    while (r.link.continuityLosses() == 0 && r.now < 60000)
        r.run(r.now + 50, 5);
    TEST_ASSERT_EQUAL_UINT32(1, r.link.continuityLosses());
    TEST_ASSERT_FALSE(r.link.qualified());

    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Answer);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Answer);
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
    TEST_ASSERT_EQUAL_UINT32(5000, FcLink::kUnsupportedRecheckMs);

    Rig r;
    r.fc.beBetaflight(25, 12, 4);

    r.run(1000);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, r.link.state());
    TEST_ASSERT_FALSE(r.link.cameraControlPermitted());

    r.fc.beBetaflight(25, 12, 5);

    r.run(r.now + 3500, 5);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, r.link.state());

    r.run(r.now + 3000, 5);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
}

void a_reply_too_short_to_decode_restarts_the_sequence()
{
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

void a_partially_answering_fc_expires_on_completion_not_silence()
{
    Rig r(100);
    r.fc.setReply(MSP_FC_VARIANT, MspWireFc::Reply::Silent);

    r.run(1);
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

void with_its_own_sources_a_refused_probe_is_asked_again()
{
    OwnSourcesRig r;
    r.fc.beInav(9, 0, 0);
    r.fc.setReply(MSP2_INAV_CUSTOM_OSD_ELEMENTS, MspWireFc::Reply::Unsendable);

    r.run(3000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_FALSE(r.link.osdBackendEnabled());

    r.fc.setReply(MSP2_INAV_CUSTOM_OSD_ELEMENTS, MspWireFc::Reply::Answer);
    r.run(r.now + FcExchange::kRetryMs);
    TEST_ASSERT_TRUE(r.link.osdBackendEnabled());
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP2_INAV_CUSTOM_OSD_ELEMENTS));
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

namespace
{

void expectMap(const FcLink &link, const uint8_t want[RxMap::kSticks])
{
    RxMap m = {};
    TEST_ASSERT_TRUE(link.rxMap(m));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, m.source, RxMap::kSticks);
}

bool hasMap(const FcLink &link)
{
    RxMap m;
    return link.rxMap(m);
}

int historyIndex(const MspWireFc &fc, uint16_t cmd)
{
    for (uint8_t i = 0; i < fc.historyLength(); i++)
        if (fc.historyAt(i) == cmd)
            return i;
    return -1;
}

const uint8_t kTaer[] = {1, 2, 3, 0};

} // namespace

void the_standalone_never_asks_the_fcs_channel_map()
{
    for (int inav = 0; inav < 2; inav++)
    {
        Rig r;
        if (inav)
            r.fc.beInav(9, 0, 0);
        r.fc.setInavArmingFlags(0);
        r.link.setRxMapWanted(true);
        r.run(30000, 5);
        TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
        TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RX_MAP));
        TEST_ASSERT_FALSE(hasMap(r.link));
    }
}

void with_its_own_sources_the_map_is_read_once_while_wanted()
{
    const uint8_t bfTaer[] = {1, 2, 3, 0, 4, 5, 6, 7};
    for (int inav = 0; inav < 2; inav++)
    {
        OwnSourcesRig r;
        if (inav)
        {
            r.fc.beInav(9, 0, 0);
            r.fc.setRxMap(kTaer, sizeof kTaer);
        }
        else
        {
            r.fc.setRxMap(bfTaer, sizeof bfTaer);
        }
        r.link.setRxMapWanted(true);
        TEST_ASSERT_FALSE(hasMap(r.link));

        r.run(3000);
        expectMap(r.link, kTaer);
        r.run(30000);
        TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_RX_MAP));
    }
}

void with_its_own_sources_the_map_waits_until_wanted()
{
    OwnSourcesRig r;
    r.run(5000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP_RX_MAP));

    r.link.setRxMapWanted(true);
    r.run(r.now + 1000);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_RX_MAP));
    const uint8_t aetr[] = {0, 1, 3, 2};
    expectMap(r.link, aetr);
}

void a_pending_map_is_not_asked_again_once_unwanted()
{
    OwnSourcesRig r;
    r.fc.setReply(MSP_RX_MAP, MspWireFc::Reply::Silent);
    r.link.setRxMapWanted(true);
    while (r.fc.requestCount(MSP_RX_MAP) == 0 && r.now < 5000)
        r.step();
    r.run(r.now + 2 * kMspDeadlineMs);
    r.link.setRxMapWanted(false);

    r.run(r.now + 3 * FcExchange::kRetryMs);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_RX_MAP));

    r.fc.setReply(MSP_RX_MAP, MspWireFc::Reply::Answer);
    r.link.setRxMapWanted(true);
    r.run(r.now + 1000);
    TEST_ASSERT_EQUAL_UINT32(2, r.fc.requestCount(MSP_RX_MAP));
    TEST_ASSERT_TRUE(hasMap(r.link));
}

void inavs_probe_goes_before_the_map()
{
    OwnSourcesRig r;
    r.fc.beInav(9, 0, 0);
    r.link.setRxMapWanted(true);
    r.run(3000);
    const int probe = historyIndex(r.fc, MSP2_INAV_CUSTOM_OSD_ELEMENTS);
    const int map = historyIndex(r.fc, MSP_RX_MAP);
    TEST_ASSERT_TRUE(probe >= 0);
    TEST_ASSERT_TRUE(map > probe);
}

void an_unanswered_map_is_asked_again_and_settles_on_the_answer()
{
    const MspWireFc::Reply lost[] = {MspWireFc::Reply::Silent, MspWireFc::Reply::Unsendable};
    for (const MspWireFc::Reply mode : lost)
    {
        OwnSourcesRig r;
        r.fc.setRxMap(kTaer, sizeof kTaer);
        r.fc.setReply(MSP_RX_MAP, mode);
        r.link.setRxMapWanted(true);

        r.run(3000);
        TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
        TEST_ASSERT_FALSE(hasMap(r.link));
        if (mode == MspWireFc::Reply::Silent)
        {
            TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_RX_MAP));
        }

        r.fc.setReply(MSP_RX_MAP, MspWireFc::Reply::Answer);
        r.run(r.now + FcExchange::kRetryMs);
        expectMap(r.link, kTaer);
        TEST_ASSERT_EQUAL_UINT32(0, r.link.continuityLosses());
    }
}

void a_refused_or_invalid_map_is_none_and_not_asked_again()
{
    for (int invalid = 0; invalid < 2; invalid++)
    {
        OwnSourcesRig r;
        if (invalid)
        {
            const uint8_t twice[] = {0, 1, 3, 3};
            r.fc.setRxMap(twice, sizeof twice);
        }
        else
        {
            r.fc.setReply(MSP_RX_MAP, MspWireFc::Reply::Error);
        }
        r.link.setRxMapWanted(true);

        r.run(3000 + 3 * FcExchange::kRetryMs);
        TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP_RX_MAP));
        TEST_ASSERT_FALSE(hasMap(r.link));
        TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    }
}

void the_probe_and_the_map_do_not_hold_each_other_up()
{
    {
        OwnSourcesRig r;
        r.fc.beInav(9, 0, 0);
        r.fc.setReply(MSP2_INAV_CUSTOM_OSD_ELEMENTS, MspWireFc::Reply::Silent);
        r.link.setRxMapWanted(true);
        r.run(4000);
        TEST_ASSERT_TRUE(hasMap(r.link));
        TEST_ASSERT_FALSE(r.link.osdCapable());
    }
    {
        OwnSourcesRig r;
        r.fc.beInav(9, 0, 0);
        r.fc.setReply(MSP_RX_MAP, MspWireFc::Reply::Silent);
        r.link.setRxMapWanted(true);
        r.run(4000);
        TEST_ASSERT_TRUE(r.link.osdCapable());
        TEST_ASSERT_FALSE(hasMap(r.link));
    }
}

void the_map_goes_with_the_fc_and_is_read_again_on_its_return()
{
    OwnSourcesRig r;
    r.link.setRxMapWanted(true);
    r.run(1000);
    TEST_ASSERT_TRUE(hasMap(r.link));

    r.link.fcAbsent();
    TEST_ASSERT_FALSE(hasMap(r.link));

    r.run(r.now + 1000);
    TEST_ASSERT_TRUE(hasMap(r.link));
    TEST_ASSERT_EQUAL_UINT32(2, r.fc.requestCount(MSP_RX_MAP));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_supported_betaflight_identifies_and_polls_its_own_adapter);
    RUN_TEST(a_supported_inav_identifies_and_polls_its_own_adapter);
    RUN_TEST(the_api_major_is_the_second_byte_of_the_reply);
    RUN_TEST(an_unsupported_variant_polls_nothing_at_all);
    RUN_TEST(a_build_below_the_floor_polls_nothing_at_all);
    RUN_TEST(an_unsupported_build_still_drains_the_wire_for_other_protocols);
    RUN_TEST(the_capability_probe_runs_only_after_the_version_floor);
    RUN_TEST(an_inav_with_the_programming_framework_is_osd_capable);
    RUN_TEST(an_inav_that_refuses_the_probe_keeps_control_and_loses_the_osd);
    RUN_TEST(an_unanswered_probe_is_asked_again_and_settles_on_the_answer);
    RUN_TEST(the_poll_keeps_its_share_while_the_probe_goes_unanswered);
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
    RUN_TEST(with_its_own_sources_a_refused_probe_is_asked_again);
    RUN_TEST(with_its_own_sources_the_input_decides_control_once_identified);
    RUN_TEST(with_its_own_sources_samples_come_from_the_input_once_identified);
    RUN_TEST(with_its_own_sources_an_osd_write_goes_with_no_poll);
    RUN_TEST(with_its_own_sources_the_reading_comes_from_the_authority);
    RUN_TEST(with_its_own_sources_an_unidentified_fc_is_unknown_without_asking);
    RUN_TEST(with_its_own_sources_timed_out_writes_keep_the_association);
    RUN_TEST(an_absent_fc_drops_the_association_and_is_identified_again);
    RUN_TEST(the_standalone_never_asks_the_fcs_channel_map);
    RUN_TEST(with_its_own_sources_the_map_is_read_once_while_wanted);
    RUN_TEST(with_its_own_sources_the_map_waits_until_wanted);
    RUN_TEST(a_pending_map_is_not_asked_again_once_unwanted);
    RUN_TEST(inavs_probe_goes_before_the_map);
    RUN_TEST(an_unanswered_map_is_asked_again_and_settles_on_the_answer);
    RUN_TEST(a_refused_or_invalid_map_is_none_and_not_asked_again);
    RUN_TEST(the_probe_and_the_map_do_not_hold_each_other_up);
    RUN_TEST(the_map_goes_with_the_fc_and_is_read_again_on_its_return);
    return UNITY_END();
}
