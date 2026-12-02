// FcStage's OSD write against its passes: a change shown in one pass is on
// the wire in the next, ahead of a poll falling due there, and never more than
// one write a pass. The fake FC records each request as it is written.

#include <string.h>
#include <unity.h>

#include "CameraStack.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "FakeCameraRadio.h"
#include "FcStage.h"
#include "MemoryBlobStore.h"
#include "MspDeadline.h"
#include "MspWireFc.h"
#include "NoDetails.h"
#include "Qualification.h"
#include "ScriptedKeyStore.h"
#include "StoreSeed.h"
#include "TextCopy.h"
#include "msp_ids.h"

namespace
{

struct Host
{
    MspWireFc fc;
    MspClient msp;
    BetaflightControlPoll bfPoll;
    InavControlPoll inavPoll;
    FcLink link;
    uint32_t now;

    Host()
        : fc(), msp(kMspDeadlineMs), bfPoll(msp, kFcPollPeriodMs), inavPoll(msp, kFcPollPeriodMs),
          link(msp, kFcPollPeriodMs, kStandaloneFcFloors, bfPoll, inavPoll), now(0)
    {
    }
};

OsdElements elements(const char *status, const char *media)
{
    OsdElements e;
    copyBounded(e.status, status, kOsdElementChars);
    copyBounded(e.media, media, kOsdElementChars);
    return e;
}

const OsdElements kShown = elements("HOLD", "SET");
const OsdElements kMediaChanged = elements("HOLD", "REC");
const OsdElements kBothChanged = elements("READY", "REC");

void pass(Host &h, const OsdElements &shown, bool updating = false)
{
    h.now += 1;
    fcStageUpdate(h.now, updating, true);
    fcStageShow(OsdViewMode::Run, &shown);
}

// Qualified, showing kShown, and ended on the pass whose poll finished, so
// the client is free and the next poll is a full period away.
void showing(Host &h)
{
    fcStageBegin(h.link, true);
    for (uint32_t i = 0; i < 5000 && !h.link.qualified(); i++)
    {
        pass(h, kShown);
    }
    TEST_ASSERT_TRUE_MESSAGE(h.link.qualified(), "the host did not qualify");
    for (uint32_t i = 0; i < 1000; i++)
    {
        pass(h, kShown);
    }
    ControlSample s;
    for (uint32_t i = 0; i < 1000 && !fcStagePassSample(s); i++)
    {
        pass(h, kShown);
    }
    TEST_ASSERT_TRUE_MESSAGE(fcStagePassSample(s), "no poll finished");
    h.fc.resetCounts();
}

void aChangeIsSentByTheNextPass(Host &h, uint16_t write)
{
    pass(h, kMediaChanged);
    TEST_ASSERT_EQUAL_UINT32(0, h.fc.requestCount(write));
    pass(h, kMediaChanged);
    TEST_ASSERT_EQUAL_UINT32(1, h.fc.requestCount(write));
}

} // namespace

void setUp()
{
    mspWire = MspWire();
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    PairSet none;
    TEST_ASSERT_TRUE(seedInService(none, ConfigDefaults::make(none)));
    static ConfigRuntime runtime;
    runtime.begin();
    cameraStackBegin(runtime);
}
void tearDown() {}

static void betaflight_sends_a_change_on_the_next_pass()
{
    Host h;
    h.fc.beBetaflight(25, 12, 5);
    showing(h);
    aChangeIsSentByTheNextPass(h, MSP2_SET_TEXT);
}

static void inav_sends_a_change_on_the_next_pass()
{
    Host h;
    h.fc.beInav(8, 0, 1);
    showing(h);
    aChangeIsSentByTheNextPass(h, MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS);
}

static void a_change_shown_before_a_due_poll_goes_ahead_of_it()
{
    Host h;
    h.fc.beBetaflight(25, 12, 5);
    showing(h);

    // Two polls going out give the period on this wire, so the pass before
    // the third is known.
    uint32_t at[2] = {};
    for (uint8_t seen = 0; seen < 2;)
    {
        const uint32_t before = h.fc.requestCount(MSP_STATUS);
        pass(h, kShown);
        if (h.fc.requestCount(MSP_STATUS) != before)
        {
            at[seen++] = h.now;
        }
    }
    const uint32_t due = at[1] + (at[1] - at[0]);
    while (h.now + 2 < due) // the change is shown in the pass before the poll's
    {
        pass(h, kShown);
    }
    h.fc.resetCounts();

    for (uint32_t i = 0; i < 20; i++)
    {
        pass(h, kMediaChanged);
    }
    TEST_ASSERT_TRUE(h.fc.historyLength() >= 2);
    TEST_ASSERT_EQUAL_HEX16(MSP2_SET_TEXT, h.fc.historyAt(0));
    TEST_ASSERT_EQUAL_HEX16(MSP_STATUS, h.fc.historyAt(1));
}

static void a_change_to_both_elements_is_one_write_a_pass_status_first()
{
    Host h;
    h.fc.beBetaflight(25, 12, 5);
    showing(h);

    uint32_t writes = 0;
    for (uint32_t i = 0; i < 300; i++)
    {
        pass(h, kBothChanged);
        const uint32_t now = h.fc.requestCount(MSP2_SET_TEXT);
        TEST_ASSERT_TRUE(now - writes <= 1);
        if (writes == 0 && now == 1)
        {
            TEST_ASSERT_EQUAL_STRING("READY", h.fc.bfMessage(0));
            TEST_ASSERT_EQUAL_STRING("SET", h.fc.bfMessage(1));
        }
        writes = now;
    }
    TEST_ASSERT_EQUAL_UINT32(2, writes);
    TEST_ASSERT_EQUAL_STRING("REC", h.fc.bfMessage(1));
}

static void a_change_shown_during_an_update_waits_for_its_end()
{
    Host h;
    h.fc.beBetaflight(25, 12, 5);
    showing(h);

    for (uint32_t i = 0; i < 50; i++)
    {
        pass(h, kMediaChanged, true);
    }
    TEST_ASSERT_EQUAL_UINT8(0, h.fc.historyLength());
    aChangeIsSentByTheNextPass(h, MSP2_SET_TEXT);
}

int main()
{
    cameraStackRadioBegin(0, 0);
    UNITY_BEGIN();
    RUN_TEST(betaflight_sends_a_change_on_the_next_pass);
    RUN_TEST(inav_sends_a_change_on_the_next_pass);
    RUN_TEST(a_change_shown_before_a_due_poll_goes_ahead_of_it);
    RUN_TEST(a_change_to_both_elements_is_one_write_a_pass_status_first);
    RUN_TEST(a_change_shown_during_an_update_waits_for_its_end);
    return UNITY_END();
}
