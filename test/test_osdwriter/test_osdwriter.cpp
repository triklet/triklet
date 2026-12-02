// The OSD writer over real MSP frames -- slot ownership, no rewrite of
// unchanged content, the Betaflight and INAV writes, owned-slot
// initialisation, the 100 ms state-change latency, the OSD backend
// prerequisite and the send preference: the writer above FcLink, both adapters
// below it, and MspWireFc holding what each FC's OSD text ends up as. The three
// states that disable the OSD backend (below the version floor, an unsupported
// variant, an INAV built without custom OSD elements) are driven here on the
// wire model; the bench capture is the real proof.

#include <string.h>
#include <unity.h>

#include "FcLink.h"
#include "MspDeadline.h"
#include "MspWireFc.h"
#include "OwnSources.h"
#include "MspPayloads.h"
#include "OsdWriter.h"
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
    OsdWriter osd;
    uint32_t now;
    uint32_t samples;

    explicit Rig(uint32_t pollMs = 100, const OsdWriter::Config &cfg = OsdWriter::Config())
        : fc(), msp(kMspDeadlineMs), bfPoll(msp, pollMs), inavPoll(msp, pollMs),
          link(msp, pollMs, kStandaloneFcFloors, bfPoll, inavPoll), osd(link, cfg), now(0), samples(0) {}

    void tick(uint32_t dt = 1)
    {
        ControlSample s;
        now += dt;
        link.update(now);
        if (link.takeSample(s))
            samples++;
        osd.update();
    }

    void run(uint32_t ms, uint32_t dt = 1)
    {
        const uint32_t until = now + ms;
        while (now < until)
            tick(dt);
    }

    // Until the writer reports every owned slot in step, or the budget is spent.
    bool runUntilInSync(uint32_t budget = 5000)
    {
        for (uint32_t i = 0; i < budget; i++)
        {
            tick();
            if (osd.inSync())
                return true;
        }
        return false;
    }

    uint32_t osdWrites() const
    {
        return fc.requestCount(MSP2_SET_TEXT) + fc.requestCount(MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS);
    }

    void betaflightQualified()
    {
        fc.beBetaflight(25, 12, 5);
        while (!link.qualified() && now < 3000)
            run(50);
        TEST_ASSERT_TRUE_MESSAGE(link.qualified(), "the Betaflight rig did not qualify");
    }

    void inavQualified()
    {
        fc.beInav(8, 0, 1);
        fc.setInavArmingFlags(0);
        while (!link.qualified() && now < 3000)
            run(50);
        TEST_ASSERT_TRUE_MESSAGE(link.qualified(), "the INAV rig did not qualify");
    }
};

OsdElements elements(const char *status, const char *media)
{
    OsdElements e;
    strncpy(e.status, status, kOsdElementChars);
    e.status[kOsdElementChars] = 0;
    strncpy(e.media, media, kOsdElementChars);
    e.media[kOsdElementChars] = 0;
    return e;
}

// The three causes that leave the slot unsettled, asserted together. Every test
// that pins one of them also pins the other two at zero -- that is the claim
// being made, that the cause is counted APART -- so a fourth cause is added
// here once instead of to each of them.
void assertUnsettled(const OsdWriteDiag &d, uint32_t timedOut, uint32_t undeliverable,
                     uint32_t aborted)
{
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(timedOut, d.timedOut, "timed out");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(undeliverable, d.undeliverable, "undeliverable");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(aborted, d.aborted, "aborted");
}

} // namespace

// ---- owned-slot initialisation: the backend coming up ----------------------

static void betaflight_writes_every_owned_slot_before_anything_is_shown()
{
    Rig r;
    r.betaflightQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    // Both owned slots, once each, blank -- nothing has been shown yet -- and
    // the two unowned slots untouched.
    TEST_ASSERT_EQUAL_UINT32(2, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.bfMessageWrites(0));
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.bfMessageWrites(1));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.bfMessageWrites(2));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.bfMessageWrites(3));
    TEST_ASSERT_EQUAL_STRING(" ", r.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING(" ", r.fc.bfMessage(1));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS));

    // And then nothing: a slot known blank is not written blank again.
    r.run(2000);
    TEST_ASSERT_EQUAL_UINT32(2, r.fc.requestCount(MSP2_SET_TEXT));
}

static void inav_writes_every_owned_element_whole()
{
    Rig r;
    r.inavQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    TEST_ASSERT_EQUAL_UINT32(2, r.fc.requestCount(MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS));
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.inavElementWrites(0));
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.inavElementWrites(1));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.inavElementWrites(2));
    TEST_ASSERT_EQUAL_UINT32(0, r.fc.requestCount(MSP2_SET_TEXT));

    // The whole element -- index, text part, two empty parts, always
    // visible, fifteen spaces. The fake refused anything shorter than 28.
    const uint8_t *e = r.fc.inavElement(1);
    TEST_ASSERT_EQUAL_UINT8(1, e[0]);
    TEST_ASSERT_EQUAL_UINT8(kInavElementTypeText, e[1]);
    TEST_ASSERT_EQUAL_UINT8(0, e[2]);
    TEST_ASSERT_EQUAL_UINT8(0, e[3]);
    for (uint8_t i = 4; i < 13; i++)
        TEST_ASSERT_EQUAL_UINT8(0, e[i]);
    char text[16];
    r.fc.inavElementText(1, text);
    TEST_ASSERT_EQUAL_STRING("               ", text);
}

// ---- shown content, ordering, and no rewrite of an unchanged slot -----------

static void shown_content_reaches_the_fc_element_one_first()
{
    Rig r;
    r.betaflightQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
    while (r.fc.requestCount(MSP2_SET_TEXT) < 3 && r.now < 10000)
        r.tick();
    TEST_ASSERT_EQUAL_STRING_MESSAGE("FRNT VID READY", r.fc.bfMessage(0),
                                     "element 1 was not the first write");
    TEST_ASSERT_EQUAL_STRING(" ", r.fc.bfMessage(1));

    TEST_ASSERT_TRUE(r.runUntilInSync());
    TEST_ASSERT_EQUAL_STRING("BAT 72% 42MIN", r.fc.bfMessage(1));
    TEST_ASSERT_EQUAL_UINT32(4, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_EQUAL_UINT32(4, r.osd.writeDiag().delivered);
}

static void unchanged_content_is_not_rewritten()
{
    Rig r;
    r.betaflightQualified();
    r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
    TEST_ASSERT_TRUE(r.runUntilInSync());
    const uint32_t before = r.fc.requestCount(MSP2_SET_TEXT);

    for (int i = 0; i < 20; i++)
    {
        r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
        r.run(100);
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(before, r.fc.requestCount(MSP2_SET_TEXT),
                                     "an unchanged slot was rewritten");

    // Only element 2 changes: exactly one write, to its slot.
    r.osd.show(elements("FRNT VID READY", "BAT 71% 41MIN"));
    TEST_ASSERT_TRUE(r.runUntilInSync());
    TEST_ASSERT_EQUAL_UINT32(before + 1, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_EQUAL_STRING("BAT 71% 41MIN", r.fc.bfMessage(1));
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", r.fc.bfMessage(0));
}

static void owned_slots_are_configuration()
{
    // The bridge writes only the slots it owns, and which those are is
    // a setting -- here the third and fourth on each platform.
    OsdWriter::Config cfg;
    cfg.slot[0] = 2;
    cfg.slot[1] = 3;

    Rig bf(100, cfg);
    bf.betaflightQualified();
    bf.osd.show(elements("CAM3 REC 00:10", "BAT 50%"));
    TEST_ASSERT_TRUE(bf.runUntilInSync());
    TEST_ASSERT_EQUAL_UINT32(0, bf.fc.bfMessageWrites(0));
    TEST_ASSERT_EQUAL_UINT32(0, bf.fc.bfMessageWrites(1));
    TEST_ASSERT_EQUAL_STRING("CAM3 REC 00:10", bf.fc.bfMessage(2));
    TEST_ASSERT_EQUAL_STRING("BAT 50%", bf.fc.bfMessage(3));

    Rig inav(100, cfg);
    inav.inavQualified();
    inav.osd.show(elements("CAM3 REC 00:10", "BAT 50%"));
    TEST_ASSERT_TRUE(inav.runUntilInSync());
    TEST_ASSERT_EQUAL_UINT32(0, inav.fc.inavElementWrites(0));
    TEST_ASSERT_EQUAL_UINT32(0, inav.fc.inavElementWrites(1));
    char text[16];
    inav.fc.inavElementText(2, text);
    TEST_ASSERT_EQUAL_STRING("CAM3 REC 00:10 ", text);
    inav.fc.inavElementText(3, text);
    TEST_ASSERT_EQUAL_STRING("BAT 50%        ", text);
}

static void a_slot_the_platform_does_not_have_is_refused_before_the_wire()
{
    OsdWriter::Config cfg;
    cfg.slot[0] = 0;
    cfg.slot[1] = 4; // Betaflight has four: 0..3

    Rig r(100, cfg);
    r.betaflightQualified();
    r.run(3000);
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_EQUAL_UINT32(1, r.fc.bfMessageWrites(0));
    TEST_ASSERT_FALSE(r.osd.inSync());
}

// ---- the backend disabled: no write, in each state, on the wire model -------

static void nothing_is_written_below_the_version_floor()
{
    Rig r;
    r.fc.beBetaflight(4, 5, 3);
    r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
    r.run(3000);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVersion, r.link.state());

    // Every otherwise-unconditional write: owned-slot initialisation, the
    // shown content, and the send preference's blanking on the way off.
    r.osd.setSendPreference(false);
    r.run(3000);
    r.osd.setSendPreference(true);
    r.run(3000);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.osdWrites(),
                                     "an OSD write reached a build below the floor");
    TEST_ASSERT_EQUAL_UINT32(0, r.osd.writeDiag().issued);
}

static void nothing_is_written_to_an_unsupported_variant()
{
    Rig r;
    r.fc.beVariant("ARDU", 4, 5, 0);
    r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
    r.run(3000);
    TEST_ASSERT_EQUAL(FcState::UnsupportedVariant, r.link.state());
    r.osd.setSendPreference(false);
    r.run(3000);
    TEST_ASSERT_EQUAL_UINT32(0, r.osdWrites());
}

static void nothing_is_written_to_an_inav_without_custom_elements()
{
    // The telemetry-disabled compatibility state: control stays active, and no
    // platform OSD write is made.
    Rig r;
    r.fc.setReply(MSP2_INAV_CUSTOM_OSD_ELEMENTS, MspWireFc::Reply::Error);
    r.inavQualified();
    r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
    r.run(3000);

    TEST_ASSERT_TRUE(r.link.cameraControlPermitted());
    TEST_ASSERT_TRUE(r.samples > 0);
    TEST_ASSERT_FALSE(r.link.osdBackendEnabled());
    TEST_ASSERT_EQUAL_UINT32(0, r.osdWrites());
}

static void nothing_is_written_while_the_fc_is_not_identified()
{
    Rig r;
    r.fc.setReply(MSP_FC_VARIANT, MspWireFc::Reply::Silent);
    r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
    r.run(5000);
    TEST_ASSERT_EQUAL(FcState::NotIdentified, r.link.state());
    TEST_ASSERT_EQUAL_UINT32(0, r.osdWrites());
}

static void the_link_refuses_a_write_while_the_backend_is_disabled()
{
    // The OSD backend prerequisite below the writer: whatever asks, the link
    // says no until the three terms (variant supported, floor passed, OSD
    // capability present) hold.
    Rig r;
    TEST_ASSERT_FALSE(r.link.submitOsdText(0, "X"));
    r.fc.beBetaflight(25, 12, 5);
    while (r.link.state() != FcState::Supported && r.now < 3000)
        r.tick();
    TEST_ASSERT_TRUE(r.link.osdBackendEnabled());
    r.run(2000);
    TEST_ASSERT_TRUE(r.link.submitOsdText(0, "X"));
    TEST_ASSERT_FALSE_MESSAGE(r.link.submitOsdText(0, "Y"), "a second write was accepted while one was pending");
}

// ---- the send preference, natively; the bench capture is the other half -----

static void a_boot_with_the_preference_off_writes_nothing()
{
    OsdWriter::Config cfg;
    cfg.sendEnabled = false;

    Rig r(100, cfg);
    r.betaflightQualified();
    r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
    r.run(3000);
    r.osd.show(elements("FRNT REC 00:05", "BAT 72% 41MIN"));
    r.run(3000);

    TEST_ASSERT_TRUE(r.link.osdBackendEnabled());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.osdWrites(), "a boot with OSD off wrote the OSD");
    TEST_ASSERT_TRUE(r.osd.relinquished());
}

// The firmware's writer exists before the configuration loads, so the stored
// value arrives through startWith(); it must be a boot with that value and not
// a user turning it off, which would blank both slots. The pass then hands the
// same value on every tick, which must change nothing.
static void a_stored_preference_off_at_start_up_writes_nothing()
{
    Rig r;
    r.osd.startWith(false);
    r.betaflightQualified();
    for (int i = 0; i < 30; i++)
    {
        r.osd.setSendPreference(false);
        r.osd.show(elements(i % 2 ? "FRNT REC 00:06" : "FRNT REC 00:07", "BAT 71% 41MIN"));
        r.run(200);
    }

    TEST_ASSERT_TRUE(r.link.osdBackendEnabled());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.osdWrites(), "a stored OSD off wrote the OSD at start-up");
    TEST_ASSERT_TRUE(r.osd.relinquished());

    // Turned on from the page: owned-slot initialisation, then what should be
    // shown.
    r.osd.setSendPreference(true);
    TEST_ASSERT_TRUE(r.runUntilInSync());
    TEST_ASSERT_EQUAL_STRING("FRNT REC 00:06", r.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING("BAT 71% 41MIN", r.fc.bfMessage(1));
}

static void a_stored_preference_on_at_start_up_is_the_default_boot()
{
    Rig r;
    r.osd.startWith(true);
    r.betaflightQualified();
    r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
    TEST_ASSERT_TRUE(r.runUntilInSync());
    TEST_ASSERT_FALSE(r.osd.relinquished());
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", r.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING("BAT 72% 42MIN", r.fc.bfMessage(1));
}

static void turning_the_preference_off_blanks_both_once_and_then_nothing()
{
    Rig r;
    r.betaflightQualified();
    r.osd.show(elements("FRNT REC 00:05", "BAT 72% 42MIN"));
    TEST_ASSERT_TRUE(r.runUntilInSync());
    const uint32_t before = r.fc.requestCount(MSP2_SET_TEXT);

    r.osd.setSendPreference(false);
    while (!r.osd.relinquished() && r.now < 20000)
        r.tick();
    TEST_ASSERT_TRUE(r.osd.relinquished());
    TEST_ASSERT_EQUAL_UINT32(before + 2, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_EQUAL_STRING(" ", r.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING(" ", r.fc.bfMessage(1));

    // A session of camera-state changes: nothing.
    for (int i = 0; i < 20; i++)
    {
        r.osd.show(elements(i % 2 ? "FRNT REC 00:06" : "FRNT REC 00:07", "BAT 71% 41MIN"));
        r.run(200);
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(before + 2, r.fc.requestCount(MSP2_SET_TEXT),
                                     "a relinquished slot was written");

    // On again: owned-slot initialisation -- every owned slot -- then normal
    // updates.
    r.osd.setSendPreference(true);
    TEST_ASSERT_TRUE(r.runUntilInSync());
    TEST_ASSERT_EQUAL_UINT32(before + 4, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_EQUAL_STRING("FRNT REC 00:06", r.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING("BAT 71% 41MIN", r.fc.bfMessage(1));
}

// ---- owned-slot initialisation across a continuity loss ---------------------

static void an_fc_that_restarts_has_its_owned_slots_written_again()
{
    Rig r;
    r.betaflightQualified();
    r.osd.show(elements("FRNT VID READY", "BAT 72% 42MIN"));
    TEST_ASSERT_TRUE(r.runUntilInSync());
    const uint32_t before = r.fc.requestCount(MSP2_SET_TEXT);

    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Silent);
    while (r.link.continuityLosses() == 0 && r.now < 60000)
        r.run(50, 5);
    TEST_ASSERT_EQUAL_UINT32(1, r.link.continuityLosses());
    TEST_ASSERT_FALSE(r.osd.inSync());

    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Answer);
    r.fc.setReply(MSP_RC, MspWireFc::Reply::Answer);
    TEST_ASSERT_TRUE(r.runUntilInSync(20000));

    // The same content as before, written again: the FC that came back shows
    // whatever it persisted, and nothing about it is trusted.
    TEST_ASSERT_EQUAL_UINT32(before + 2, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", r.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING("BAT 72% 42MIN", r.fc.bfMessage(1));
}

// ---- outcomes ---------------------------------------------------------------

static void a_write_that_times_out_is_retried_and_a_refusal_is_not()
{
    Rig r;
    r.betaflightQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    r.fc.setReply(MSP2_SET_TEXT, MspWireFc::Reply::Silent);
    r.osd.show(elements("FRNT REC 00:05", ""));
    while (r.osd.writeDiag().timedOut == 0 && r.now < 20000)
        r.tick();
    TEST_ASSERT_EQUAL_UINT32(1, r.osd.writeDiag().timedOut);
    TEST_ASSERT_FALSE(r.osd.inSync());

    r.fc.setReply(MSP2_SET_TEXT, MspWireFc::Reply::Answer);
    TEST_ASSERT_TRUE(r.runUntilInSync(20000));
    TEST_ASSERT_EQUAL_STRING("FRNT REC 00:05", r.fc.bfMessage(0));

    // Refused: the FC saw the bytes and said no. Asking again gets the same
    // answer, so the slot is settled and the wire goes quiet.
    r.fc.setReply(MSP2_SET_TEXT, MspWireFc::Reply::Error);
    r.osd.show(elements("FRNT REC 00:06", ""));
    TEST_ASSERT_TRUE(r.runUntilInSync(20000));
    TEST_ASSERT_EQUAL_UINT32(1, r.osd.writeDiag().refused);
    const uint32_t after = r.fc.requestCount(MSP2_SET_TEXT);
    r.run(3000);
    TEST_ASSERT_EQUAL_UINT32(after, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_EQUAL_STRING("FRNT REC 00:05", r.fc.bfMessage(0));
}

// ---- where the write falls ----------------------------------------------------

static void the_write_never_splits_a_poll()
{
    // A poll's channels are read straight behind its status. A write submitted
    // while a poll is open waits for it to close.
    Rig r;
    r.betaflightQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    // Show at the moment MSP_RC has just gone out: the poll is open.
    const uint32_t rc = r.fc.requestCount(MSP_RC);
    while (r.fc.requestCount(MSP_RC) == rc)
        r.tick();
    r.fc.resetCounts();
    r.osd.show(elements("FRNT REC 00:05", ""));
    while (r.fc.requestCount(MSP2_SET_TEXT) == 0 && r.now < 10000)
        r.tick();

    uint8_t at = 0;
    while (at < r.fc.historyLength() && r.fc.historyAt(at) != MSP2_SET_TEXT)
        at++;
    TEST_ASSERT_TRUE(at < r.fc.historyLength());
    // MSP_RC's answer closed the poll and the write was the next request; then
    // the next poll, status first.
    TEST_ASSERT_EQUAL_MESSAGE(0, at, "something went out between the open poll and the write");
    r.run(400);
    TEST_ASSERT_EQUAL_MESSAGE(MSP_STATUS, r.fc.historyAt(at + 1), "the write was not followed by a fresh poll");
    TEST_ASSERT_EQUAL(MSP_RC, r.fc.historyAt(at + 2));
}

static void changed_content_leaves_within_one_poll_period_at_ten_hertz()
{
    // A native rehearsal of the 100 ms state-change latency: at the 10 Hz
    // control poll, the poll running, both changed elements are on the wire
    // inside 100 ms of being shown. The bench measures the real thing.
    Rig r(100);
    r.betaflightQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    uint32_t worst = 0;
    for (int i = 0; i < 10; i++)
    {
        r.run(37);
        const uint32_t before = r.fc.requestCount(MSP2_SET_TEXT);
        const uint32_t shown = r.now;
        r.osd.show(elements(i % 2 ? "FRNT REC 00:05" : "FRNT REC 00:06",
                            i % 2 ? "BAT 72% 42MIN" : "BAT 71% 42MIN"));
        while (r.fc.requestCount(MSP2_SET_TEXT) < before + 2 && r.now < shown + 1000)
            r.tick();
        const uint32_t took = r.now - shown;
        if (took > worst)
            worst = took;
    }
    TEST_ASSERT_TRUE_MESSAGE(worst <= 100, "both elements were not submitted within 100 ms");
    TEST_ASSERT_TRUE_MESSAGE(r.samples > 0, "control samples stopped while the OSD was written");
}

static void a_reading_due_at_the_same_boundary_goes_before_the_write()
{
    Rig r;
    r.betaflightQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    const uint32_t rc = r.fc.requestCount(MSP_RC);
    while (r.fc.requestCount(MSP_RC) == rc)
        r.tick();
    r.link.requestArmedReading(r.now + 2000);
    r.osd.show(elements("FRNT REC 00:05", ""));

    ArmedReading reading = ArmedReading::Unknown;
    bool taken = false;
    while (r.fc.requestCount(MSP2_SET_TEXT) < 3 && r.now < 10000)
    {
        r.tick();
        if (!taken && r.link.takeArmedReading(reading))
            taken = true;
    }
    TEST_ASSERT_TRUE_MESSAGE(taken, "the write went out before the reading resolved");
    TEST_ASSERT_EQUAL(ArmedReading::Disarmed, reading);
    TEST_ASSERT_TRUE(r.runUntilInSync());
}

// ---- terminal cause, kept apart ---------------------------------------------

// The port would not take the frame, so it never went out. Nothing was
// measured about the FC here -- it is answering everything else -- which is
// why this is not a timeout and is counted apart from one.
static void a_write_the_port_would_not_take_is_undeliverable()
{
    Rig r;
    r.betaflightQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    const uint32_t before = r.fc.requestCount(MSP2_SET_TEXT);

    r.fc.acceptWrites(false);
    r.osd.show(elements("FRNT REC 00:05", ""));
    while (r.osd.writeDiag().undeliverable == 0 && r.now < 20000)
        r.tick();

    assertUnsettled(r.osd.writeDiag(), 0, 1, 0);

    // It never reached the wire, and the slot is not settled by it.
    TEST_ASSERT_EQUAL_UINT32(before, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_FALSE(r.osd.inSync());

    // The port taking frames again is all it needs; the content still goes.
    r.fc.acceptWrites(true);
    TEST_ASSERT_TRUE(r.runUntilInSync(20000));
    TEST_ASSERT_EQUAL_STRING("FRNT REC 00:05", r.fc.bfMessage(0));
}

// Continuity loss abandons a write for an FC that is gone. That is the
// association changing underneath the transaction, not a measurement of the
// path, so it is neither a timeout nor an undeliverable frame.
static void a_write_abandoned_by_redetection_is_aborted()
{
    Rig r;
    r.betaflightQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    // The OSD write is silenced TOO, which is what makes this different from
    // an_fc_that_restarts_has_its_owned_slots_written_again above: an abort
    // needs a write still outstanding when continuity goes, and a write the FC
    // answers completes as Delivered with nothing left to abandon. Silencing
    // MSP_STATUS as well is what carries the link to kContinuityTimeouts.
    r.fc.setReply(MSP2_SET_TEXT, MspWireFc::Reply::Silent);
    r.fc.setReply(MSP_STATUS, MspWireFc::Reply::Silent);
    r.osd.show(elements("FRNT REC 00:07", ""));

    while (r.osd.writeDiag().aborted == 0 && r.now < 40000)
        r.tick();
    TEST_ASSERT_EQUAL_UINT32(1, r.osd.writeDiag().aborted);

    // Not in sync afterwards -- though that is forgetShown() on a backend that
    // has gone down, not settlesSlot(): an abort always arrives with the
    // association already gone. Either way the FC that comes back shows
    // whatever it persisted, so the content is written again.
    TEST_ASSERT_FALSE(r.osd.inSync());
}

// The two the FC itself reports still settle the slot, and are still counted
// apart from each other: '>' and '!' are different answers.
static void the_answered_outcomes_settle_the_slot_and_count_apart()
{
    Rig r;
    r.betaflightQualified();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    // Owned-slot initialisation's two opening blanks are delivered, and
    // nothing else has moved.
    TEST_ASSERT_EQUAL_UINT32(2, r.osd.writeDiag().delivered);
    TEST_ASSERT_EQUAL_UINT32(0, r.osd.writeDiag().refused);
    assertUnsettled(r.osd.writeDiag(), 0, 0, 0);

    r.fc.setReply(MSP2_SET_TEXT, MspWireFc::Reply::Error);
    r.osd.show(elements("FRNT REC 00:08", ""));
    TEST_ASSERT_TRUE(r.runUntilInSync(20000));

    TEST_ASSERT_EQUAL_UINT32(1, r.osd.writeDiag().refused);
    assertUnsettled(r.osd.writeDiag(), 0, 0, 0);
}

static void inav_carries_the_text_space_padded_to_fifteen()
{
    Rig r;
    r.inavQualified();
    r.osd.show(elements("CAM1 REC 01:23", "BAT 9% 5MIN"));
    TEST_ASSERT_TRUE(r.runUntilInSync());

    char text[16];
    r.fc.inavElementText(0, text);
    TEST_ASSERT_EQUAL_STRING("CAM1 REC 01:23 ", text);
    r.fc.inavElementText(1, text);
    TEST_ASSERT_EQUAL_STRING("BAT 9% 5MIN    ", text);
    TEST_ASSERT_TRUE(r.samples > 0);
}

// ---- a link with its own sources: no poll, so no boundary ------------------

namespace
{

struct OwnSourcesRig : OwnSourcesLink
{
    OsdWriter osd;

    OwnSourcesRig()
        : OwnSourcesLink(kMspDeadlineMs), osd(link) {}

    void run(uint32_t ms)
    {
        const uint32_t until = now + ms;
        while (now < until)
        {
            step();
            osd.update();
        }
    }

    bool runUntilInSync(uint32_t budget = 5000)
    {
        for (uint32_t i = 0; i < budget; i++)
        {
            run(1);
            if (osd.inSync())
                return true;
        }
        return false;
    }

    void betaflightSupported()
    {
        fc.beBetaflight(25, 12, 5);
        while (link.state() != FcState::Supported && now < 3000)
            run(50);
        TEST_ASSERT_EQUAL_MESSAGE(FcState::Supported, link.state(), "the Betaflight rig did not identify");
    }
};

} // namespace

static void with_no_poll_both_elements_go_back_to_back()
{
    OwnSourcesRig r;
    r.betaflightSupported();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    r.osd.show(elements("GOPRO", "REC 00:01"));
    const uint32_t from = r.now;
    TEST_ASSERT_TRUE(r.runUntilInSync());
    TEST_ASSERT_EQUAL_STRING("GOPRO", r.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING("REC 00:01", r.fc.bfMessage(1));
    // Each write waits only for the one before it: no poll period between them.
    TEST_ASSERT_TRUE(r.now - from < 20);
}

static void with_no_poll_an_absent_fc_is_rewritten_once_back()
{
    OwnSourcesRig r;
    r.betaflightSupported();
    r.osd.show(elements("GOPRO", "STBY"));
    TEST_ASSERT_TRUE(r.runUntilInSync());
    const uint32_t before = r.fc.requestCount(MSP2_SET_TEXT);

    r.link.fcAbsent();
    r.run(1);
    TEST_ASSERT_FALSE(r.osd.inSync());

    while (r.link.state() != FcState::Supported && r.now < 10000)
        r.run(50);
    TEST_ASSERT_TRUE(r.runUntilInSync());
    TEST_ASSERT_EQUAL_UINT32(before + 2, r.fc.requestCount(MSP2_SET_TEXT));
    TEST_ASSERT_EQUAL_STRING("GOPRO", r.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING("STBY", r.fc.bfMessage(1));
}

static void with_no_poll_a_write_the_port_refuses_is_sent_again()
{
    OwnSourcesRig r;
    r.betaflightSupported();
    TEST_ASSERT_TRUE(r.runUntilInSync());

    r.fc.acceptWrites(false);
    r.osd.show(elements("GOPRO", "STBY"));
    r.run(50);
    TEST_ASSERT_TRUE(r.osd.writeDiag().undeliverable >= 1);
    TEST_ASSERT_FALSE(r.osd.inSync());

    r.fc.acceptWrites(true);
    TEST_ASSERT_TRUE(r.runUntilInSync());
    TEST_ASSERT_EQUAL_STRING("GOPRO", r.fc.bfMessage(0));
    TEST_ASSERT_EQUAL_STRING("STBY", r.fc.bfMessage(1));
    TEST_ASSERT_EQUAL(FcState::Supported, r.link.state());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(betaflight_writes_every_owned_slot_before_anything_is_shown);
    RUN_TEST(inav_writes_every_owned_element_whole);
    RUN_TEST(shown_content_reaches_the_fc_element_one_first);
    RUN_TEST(unchanged_content_is_not_rewritten);
    RUN_TEST(owned_slots_are_configuration);
    RUN_TEST(a_slot_the_platform_does_not_have_is_refused_before_the_wire);
    RUN_TEST(nothing_is_written_below_the_version_floor);
    RUN_TEST(nothing_is_written_to_an_unsupported_variant);
    RUN_TEST(nothing_is_written_to_an_inav_without_custom_elements);
    RUN_TEST(nothing_is_written_while_the_fc_is_not_identified);
    RUN_TEST(the_link_refuses_a_write_while_the_backend_is_disabled);
    RUN_TEST(a_boot_with_the_preference_off_writes_nothing);
    RUN_TEST(a_stored_preference_off_at_start_up_writes_nothing);
    RUN_TEST(a_stored_preference_on_at_start_up_is_the_default_boot);
    RUN_TEST(turning_the_preference_off_blanks_both_once_and_then_nothing);
    RUN_TEST(an_fc_that_restarts_has_its_owned_slots_written_again);
    RUN_TEST(a_write_that_times_out_is_retried_and_a_refusal_is_not);
    RUN_TEST(a_write_the_port_would_not_take_is_undeliverable);
    RUN_TEST(a_write_abandoned_by_redetection_is_aborted);
    RUN_TEST(the_answered_outcomes_settle_the_slot_and_count_apart);
    RUN_TEST(the_write_never_splits_a_poll);
    RUN_TEST(changed_content_leaves_within_one_poll_period_at_ten_hertz);
    RUN_TEST(a_reading_due_at_the_same_boundary_goes_before_the_write);
    RUN_TEST(inav_carries_the_text_space_padded_to_fifteen);
    RUN_TEST(with_no_poll_both_elements_go_back_to_back);
    RUN_TEST(with_no_poll_an_absent_fc_is_rewritten_once_back);
    RUN_TEST(with_no_poll_a_write_the_port_refuses_is_sent_again);
    return UNITY_END();
}
