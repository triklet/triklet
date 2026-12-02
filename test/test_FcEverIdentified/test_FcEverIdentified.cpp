// FcLink's latch of an FC identified at any point this run. An
// unsupported build answered, so it counts; a supported one that has since gone
// quiet still has.

#include <unity.h>

#include "FcLink.h"
#include "MspWireFc.h"
#include "msp_ids.h"

void setUp()
{
    mspWire = MspWire();
}
void tearDown() {}

namespace
{

struct Rig
{
    MspWireFc fc;
    MspClient msp;
    BetaflightControlPoll bfPoll;
    InavControlPoll inavPoll;
    FcLink link;
    uint32_t now;

    Rig()
        : fc(), msp(2000), bfPoll(msp, 100), inavPoll(msp, 100),
          link(msp, 100, kStandaloneFcFloors, bfPoll, inavPoll), now(0) {}

    void run(uint32_t until, uint32_t dt = 5)
    {
        ControlSample s;
        while (now < until)
        {
            now += dt;
            link.update(now);
            link.takeSample(s);
        }
    }

    void silenceIdentification()
    {
        fc.setReply(MSP_API_VERSION, MspWireFc::Reply::Silent);
        fc.setReply(MSP_FC_VARIANT, MspWireFc::Reply::Silent);
        fc.setReply(MSP_FC_VERSION, MspWireFc::Reply::Silent);
    }
};

} // namespace

static void an_fc_that_never_answers_was_never_identified()
{
    Rig r;
    r.silenceIdentification();
    TEST_ASSERT_FALSE(r.link.everIdentified());

    r.run(8000);
    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());
    TEST_ASSERT_FALSE(r.link.everIdentified());
}

static void a_supported_fc_is_identified()
{
    Rig r;
    r.fc.beBetaflight(25, 12, 5);

    r.run(400);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
    TEST_ASSERT_TRUE(r.link.everIdentified());
}

static void an_unsupported_build_answered_so_it_counts()
{
    Rig variant;
    variant.fc.beVariant("XXXX", 25, 12, 5);
    variant.run(1000);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVariant, variant.link.state());
    TEST_ASSERT_TRUE(variant.link.everIdentified());

    Rig version;
    version.fc.beBetaflight(4, 5, 3);
    version.run(1000);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, version.link.state());
    TEST_ASSERT_TRUE(version.link.everIdentified());
}

static void an_fc_gone_quiet_stays_identified()
{
    // An FC in passthrough: identified, then silent through the continuity
    // loss and the restarted identification.
    Rig r;
    r.fc.beBetaflight(25, 12, 5);
    r.run(400);
    TEST_ASSERT_TRUE(r.link.everIdentified());

    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);
    r.silenceIdentification();
    while (r.link.continuityLosses() == 0 && r.now < 60000)
        r.run(r.now + 50);
    TEST_ASSERT_EQUAL_UINT32(1, r.link.continuityLosses());

    r.run(r.now + 8000);
    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());
    TEST_ASSERT_TRUE(r.link.everIdentified());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(an_fc_that_never_answers_was_never_identified);
    RUN_TEST(a_supported_fc_is_identified);
    RUN_TEST(an_unsupported_build_answered_so_it_counts);
    RUN_TEST(an_fc_gone_quiet_stays_identified);
    return UNITY_END();
}
