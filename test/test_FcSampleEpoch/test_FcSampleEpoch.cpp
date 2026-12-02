// FcLink's sample epoch on a link with its own sources: the FC going away and
// coming back starts a new epoch, as a poll's redetection does.

#include <unity.h>

#include "FcLink.h"
#include "MspDeadline.h"
#include "MspWireFc.h"
#include "OwnSources.h"

namespace
{

struct Rig : OwnSourcesLink
{
    Rig()
        : OwnSourcesLink(kMspDeadlineMs)
    {
        fc.beBetaflight(25, 12, 5);
        input.isQualified = true;
        input.next.count = 1;
        input.next.values[0] = 1500;
        input.next.valid = true;
    }

    void run(uint32_t ms)
    {
        const uint32_t until = now + ms;
        while (now < until)
        {
            step();
        }
    }

    // The input's next sample, taken through the link.
    bool take(ControlSample &out)
    {
        input.pending = true;
        return link.takeSample(out);
    }
};

} // namespace

void setUp()
{
    mspWire = MspWire();
}
void tearDown() {}

static void samples_while_the_fc_stays_keep_their_epoch()
{
    Rig r;
    r.run(3000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());

    ControlSample first;
    ControlSample second;
    TEST_ASSERT_TRUE(r.take(first));
    r.run(100);
    TEST_ASSERT_TRUE(r.take(second));
    TEST_ASSERT_EQUAL_UINT32(first.epoch, second.epoch);
}

static void the_first_sample_after_the_fc_returns_carries_a_new_epoch()
{
    Rig r;
    r.run(3000);
    ControlSample before;
    TEST_ASSERT_TRUE(r.take(before));

    r.link.fcAbsent();
    ControlSample s;
    TEST_ASSERT_FALSE(r.take(s));
    r.run(3000);
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());

    ControlSample after;
    TEST_ASSERT_TRUE(r.take(after));
    TEST_ASSERT_NOT_EQUAL_UINT32(before.epoch, after.epoch);

    ControlSample next;
    TEST_ASSERT_TRUE(r.take(next));
    TEST_ASSERT_EQUAL_UINT32(after.epoch, next.epoch);
}

static void the_input_s_own_new_epoch_still_shows()
{
    Rig r;
    r.run(3000);
    ControlSample before;
    TEST_ASSERT_TRUE(r.take(before));

    r.input.next.epoch++;
    ControlSample after;
    TEST_ASSERT_TRUE(r.take(after));
    TEST_ASSERT_NOT_EQUAL_UINT32(before.epoch, after.epoch);
}

static void an_epoch_after_the_fc_returns_never_repeats_an_earlier_one()
{
    Rig r;
    r.run(3000);
    r.input.next.epoch = 2;
    ControlSample before;
    TEST_ASSERT_TRUE(r.take(before));

    // The FC comes back with an input that counts from 1 again.
    r.link.fcAbsent();
    ControlSample s;
    TEST_ASSERT_FALSE(r.take(s));
    r.run(3000);
    r.input.next.epoch = 1;
    ControlSample after;
    TEST_ASSERT_TRUE(r.take(after));
    TEST_ASSERT_NOT_EQUAL_UINT32(before.epoch, after.epoch);
    TEST_ASSERT_TRUE(after.epoch > before.epoch);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(samples_while_the_fc_stays_keep_their_epoch);
    RUN_TEST(the_first_sample_after_the_fc_returns_carries_a_new_epoch);
    RUN_TEST(the_input_s_own_new_epoch_still_shows);
    RUN_TEST(an_epoch_after_the_fc_returns_never_repeats_an_earlier_one);
    return UNITY_END();
}
