// The camera truth -- states, freshness, stale REC -- REC STOP, the warnings,
// OFFLINE at the display boundary, and the two one-shot actions that read the
// truth, Record and Change Mode, over a scripted driver with an injected clock.
// These are the native halves of Record by mode and of OFFLINE at the
// boundary; the bench halves need a GoPro reporting state and stay OPEN with
// the phase.

#include <string.h>

#include <unity.h>

#include "ActiveCamera.h"
#include "CameraActions.h"
#include "CameraBond.h"
#include "CameraPump.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "CameraTruth.h"
#include "OsdCompose.h"

void setUp() {}
void tearDown() {}

namespace
{

// A connected driver the test feeds telemetry into and reads commands from.
struct FakeDriver : public CameraDriver
{
    // The family this one serves. A GoPro unless a test says otherwise, which
    // is what the bind cases below vary.
    CameraModel family;
    CameraLinkState ls;
    bool eventPending; // a Connected event ends ActiveCamera's backoff
    CameraLinkEvent event;
    CameraTelemetry queue[8];
    uint8_t qn;
    bool pending;
    CameraCommand pendingCmd;
    CameraCommand lastSent;
    RecordDecision lastDecision; // Record's answer as the driver received it
    CameraMode lastMode;
    uint32_t sent;
    bool outcomePending;
    CameraCommandOutcome outcome;
    bool refuseModes;
    uint8_t heldSlot; // the slot connect() last named

    explicit FakeDriver(CameraModel model = CameraModel::GoPro)
        : family(model), ls(CameraLinkState::Connected), eventPending(false),
          event(CameraLinkEvent::Connected), queue(), qn(0), pending(false),
          pendingCmd(CameraCommand::None), lastSent(CameraCommand::None), lastDecision(RecordDecision::None),
          lastMode(CameraMode::Video), sent(0), outcomePending(false),
          outcome(CameraCommandOutcome::Acked), refuseModes(false), heldSlot(0) {}

    CameraProtocol protocol() const override { return cameraModelFacts(family).protocol; }
    void connect(const CameraRecord &r, uint32_t, bool) override { heldSlot = r.slot; }
    void disconnect() override { ls = CameraLinkState::Idle; }
    CameraLinkState linkState() const override { return ls; }
    // Held while the link is up.
    bool holds(const CameraRecord &r) const override
    {
        return ls == CameraLinkState::Connected && r.slot == heldSlot;
    }
    bool takeLinkEvent(CameraLinkEvent &out) override
    {
        if (!eventPending)
            return false;
        out = event;
        eventPending = false;
        return true;
    }
    void update(uint32_t) override {}

    void report(CameraTelemetry::Field f, uint32_t v, uint8_t src = 0)
    {
        if (qn < 8)
        {
            queue[qn].field = f;
            queue[qn].value = v;
            queue[qn].source = src;
            qn++;
        }
    }
    bool takeTelemetry(CameraTelemetry &out) override
    {
        if (qn == 0)
            return false;
        out = queue[0];
        for (uint8_t i = 1; i < qn; i++)
            queue[i - 1] = queue[i];
        qn--;
        return true;
    }
    // Keeps the DECISION, not a boolean: what these cases check is that
    // Record's answer survives the call (CameraDriver::sendRecord).
    bool sendRecord(RecordDecision d, uint32_t) override
    {
        if (pending || ls != CameraLinkState::Connected)
            return false;
        // A switch, not a ternary on Stop: the real drivers get -Werror=switch
        // to make them answer for a decision added later, and a fake that
        // quietly kept compiling would be the one place the coverage stops.
        switch (d)
        {
        case RecordDecision::Start:
        case RecordDecision::Still:
            pendingCmd = CameraCommand::ShutterOn;
            break;
        case RecordDecision::Stop:
            pendingCmd = CameraCommand::ShutterOff;
            break;
        case RecordDecision::None:
            return false;
        }
        pending = true;
        lastSent = pendingCmd;
        lastDecision = d;
        sent++;
        return true;
    }
    bool sendMode(CameraMode m, uint32_t) override
    {
        if (pending || refuseModes || ls != CameraLinkState::Connected)
            return false;
        pending = true;
        pendingCmd = CameraCommand::Mode;
        lastSent = pendingCmd;
        lastMode = m;
        sent++;
        return true;
    }
    bool commandPending() const override { return pending; }
    bool takeCommandOutcome(CameraCommand &which, CameraCommandOutcome &out) override
    {
        if (!outcomePending)
            return false;
        which = pendingCmd;
        out = outcome;
        outcomePending = false;
        pending = false;
        return true;
    }
    void ack(CameraCommandOutcome o = CameraCommandOutcome::Acked)
    {
        outcomePending = true;
        outcome = o;
    }
};

// Every camera in the set advertising at `now`. The cases that run selection are
// about the pass and not about detection, so each camera is heard every pass.
void hearAll(CameraScan &scan, const CameraSet &set, uint32_t now)
{
    for (uint8_t slot = 1; slot <= kCameraSlots; slot++)
    {
        const CameraRecord *r = set.bySlot(slot);
        BleAdvert a = {};
        if (r != nullptr && BleBond::unpack(*r, a.bond))
        {
            a.ms = now;
            scan.hear(a);
        }
    }
}

// The actions ask ActiveCamera which driver is serving the active camera.
// These suites are about the actions, not about selection, so the camera is
// adopted as a bind leaves it and the answer is the one scripted driver.
struct Rig
{
    FakeDriver drv;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    ActiveCamera active;
    CameraTruth truth;
    CameraActions actions;
    CameraRecord rec;
    uint16_t modes; // the enabled pilot modes, one global setting
    uint32_t now;

    Rig()
        : drv(), drivers(), scan(drivers), set(scan, 30000), active(set, drivers), truth(),
          actions(active, truth), rec(),
          modes((uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo))), now(1000)
    {
        drivers.add(drv);
        const uint8_t bond[6] = {1, 2, 3, 4, 5, 6};
        TEST_ASSERT_EQUAL_UINT8(1, set.add(CameraModel::GoPro, bond, sizeof bond, "Bench", "FRNT"));
        active.adopt(1);
        rec.slot = 1;
        rec.model = CameraModel::GoPro;
        strcpy(rec.osdName, "FRNT");
        truth.observeLink(1, CameraLinkState::Connected, now);
    }

    // Camera reports a field; the pass that follows takes it.
    void report(CameraTelemetry::Field f, uint32_t v, uint8_t src = 0)
    {
        drv.report(f, v, src);
        pump();
    }
    void pump()
    {
        CameraTelemetry t;
        while (drv.takeTelemetry(t))
            truth.apply(t, now);
        actions.update(now);
        truth.update(now);
    }
    void fresh(CameraMode mode, bool recording)
    {
        report(CameraTelemetry::Field::Mode, (uint32_t)mode);
        report(CameraTelemetry::Field::Recording, recording ? 1 : 0);
    }
    // A still press carried through to the outcome the camera gives it. The
    // capture-token cases all open this way and differ only in that outcome,
    // which is the one thing they are about.
    void stillDelivered(CameraCommandOutcome o = CameraCommandOutcome::Acked)
    {
        TEST_ASSERT_EQUAL(RecordDecision::Still, actions.record(now));
        drv.ack(o);
        pump();
    }
    OsdView view()
    {
        OsdView v;
        cameraOsdView(truth, &rec, v);
        return v;
    }
    OsdElements elements()
    {
        OsdElements e;
        osdFormat(view(), e);
        return e;
    }
};

} // namespace

// ---- States and freshness ---------------------------------------------------

static void a_held_camera_that_has_said_nothing_is_connecting()
{
    Rig r;
    TEST_ASSERT_EQUAL(CameraTruthState::Connecting, r.truth.state());
    TEST_ASSERT_FALSE(r.truth.commandable());
}

static void reports_give_video_photo_and_rec_from_the_camera_not_the_press()
{
    Rig r;
    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(CameraTruthState::Video, r.truth.state());
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_EQUAL(CameraTruthState::Photo, r.truth.state());
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Rec, r.truth.state(), "REC is what the camera confirmed");
}

static void the_encoding_a_still_capture_raises_is_not_a_recording()
{
    // The camera raises "encoding" around a still and a burst as well as while
    // recording (bench 2026-09-06). In a photo mode that is a capture, so it is
    // neither REC nor -- when it ends -- a stop the camera made by itself.
    //
    // The capture IS shown, as the PHO SHOT transient. What this case guards is
    // that it is never REC, and never REC STOP.
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.stillDelivered();
    r.report(CameraTelemetry::Field::Recording, 1); // the capture is running
    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Photo, r.truth.state(), "a still was shown as REC");
    TEST_ASSERT_EQUAL_STRING("FRNT PHO SHOT", r.elements().status);
    r.report(CameraTelemetry::Field::Recording, 0); // and it is done
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(), "a finished still was read as the camera stopping");

    // The window is the BRIDGE's 1.5 s and not the camera's encoding flag: it
    // outlives the report above and ends on its own clock. Why it is the
    // bridge's is argued at kCaptureLatchMs.
    TEST_ASSERT_EQUAL_STRING("FRNT PHO SHOT", r.elements().status);
    r.now += CameraTruth::kCaptureLatchMs;
    r.pump();
    TEST_ASSERT_EQUAL_STRING("FRNT PHO READY", r.elements().status);

    // Other is NOT a photo mode. The bridge cannot know whether the camera's
    // own preset there is capturing a still, a burst or a timelapse -- so
    // nothing is concluded from the capture, and what the camera reports is
    // reported: the OSD shows REC in whatever mode the camera reports it.
    Rig b;
    b.fresh(CameraMode::Other, false);
    b.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL(CameraTruthState::Rec, b.truth.state());

    // AND WHEN IT ENDS, NO REC STOP. The bridge never delivers a stop in Other
    // -- Record is lost there -- so every capture the camera's own
    // preset finishes would otherwise read as the camera stopping itself, and
    // a burst preset there would raise REC STOP on the goggles every time. REC
    // STOP is raised only for a recording in Video, the one mode the bridge
    // records and stops in.
    b.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE_MESSAGE(b.truth.recStop(),
                              "a capture finishing in OTH was read as the camera stopping");
    TEST_ASSERT_EQUAL_STRING("FRNT OTH", b.elements().status);
}

// A mode the bridge has not been told is the same case as one it cannot name.
// One rule covers both: an activation reaching a camera in any other mode is
// lost, as is one reaching a camera with no confirmed state. Record reads it
// that way -- recordDecision needs mode().valid -- and so do the OSD and REC
// STOP.
static void a_camera_that_has_not_reported_a_mode_claims_none()
{
    Rig r;
    // Connected and talking, but it has said nothing about its mode.
    r.report(CameraTelemetry::Field::BatteryPercent, 72);
    r.report(CameraTelemetry::Field::RemainingVideoSeconds, 42 * 60);
    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Ready, r.truth.state(),
                              "a camera with no mode reported is Ready");

    // NOT "VID READY". A Video fallback would put a canonical mode on the
    // goggles that no camera had confirmed -- the same stale confidence as an
    // unmappable preset, by another door.
    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Other, r.view().mode, "an unreported mode claimed Video");
    TEST_ASSERT_EQUAL_STRING("FRNT OTH", r.elements().status);

    // And the capacity goes with it: 42 minutes is a figure for a mode the
    // bridge cannot say the camera is in. Battery stands -- it is true of the
    // camera whatever mode it is in.
    TEST_ASSERT_FALSE_MESSAGE(r.view().capacity.valid,
                              "a capacity was shown for an unreported mode");
    TEST_ASSERT_EQUAL_STRING("BAT 72%", r.elements().media);

    // Record is lost, which is the row this agrees with.
    TEST_ASSERT_EQUAL_MESSAGE(RecordDecision::None, recordDecision(r.truth, false),
                              "Record acted in a mode the bridge had not been told");

    // A recording that ends here raises no REC STOP either: the bridge has
    // delivered no stop to be contradicted, for want of any command at all.
    r.report(CameraTelemetry::Field::Recording, 1);
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(),
                              "a recording ending in an unreported mode read as the camera stopping");
}

static void the_capture_token_is_anchored_on_the_ack_and_not_on_the_press()
{
    // The anchor is the camera's acknowledgement, never the input. A press the
    // camera refuses shows nothing at all, which is what keeps the token inside
    // the rule that nothing is shown solely because a control was issued,
    // rather than beside it.
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.stillDelivered(CameraCommandOutcome::Refused);
    TEST_ASSERT_FALSE(r.truth.capturing());
    TEST_ASSERT_EQUAL_STRING("FRNT PHO READY", r.elements().status);
}

static void a_second_delivered_press_restarts_the_capture_window()
{
    // A one-shot action loses a press only while one AWAITS acknowledgement,
    // and that round trip is far shorter than 1.5 s -- so two stills a second
    // apart both land, and the second restarts rather than being swallowed.
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.stillDelivered();

    r.now += 1000; // 1 s in: still showing, and a fresh press is deliverable
    r.pump();
    TEST_ASSERT_TRUE(r.truth.capturing());
    r.stillDelivered();

    // Had the first press owned the window it would expire 0.5 s from here.
    r.now += 1000;
    r.pump();
    TEST_ASSERT_TRUE_MESSAGE(r.truth.capturing(), "the second press did not restart the window");
    r.now += CameraTruth::kCaptureLatchMs;
    r.pump();
    TEST_ASSERT_FALSE(r.truth.capturing());
}

static void losing_the_camera_clears_the_capture_and_it_does_not_come_back()
{
    // The latch is cleared, not merely outranked: a token returning
    // after OFFLINE would read as a SECOND capture.
    //
    // Both link states that collapse to OFFLINE, because the rule is stated
    // over cameraFactsValid() once rather than per branch. Honest about what
    // the CONNECTING half proves: it passes against the per-branch version of
    // the rule as well, since observeLink() is the only writer of link_ and
    // already cleared on the Connected -> anything edge. It pins the BEHAVIOUR
    // for every OFFLINE state rather than catching a live defect.
    const CameraLinkState offline[] = {CameraLinkState::Idle, CameraLinkState::Connecting};
    for (uint8_t i = 0; i < sizeof offline / sizeof offline[0]; i++)
    {
        Rig r;
        r.fresh(CameraMode::Photo, false);
        r.stillDelivered();
        TEST_ASSERT_TRUE(r.truth.capturing());

        r.truth.observeLink(1, offline[i], r.now);
        r.pump();
        TEST_ASSERT_FALSE_MESSAGE(r.truth.capturing(), "an OFFLINE link kept the capture token");
        TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", r.elements().status);

        // Back inside what would still have been the window: nothing returns.
        r.now += 100;
        r.truth.observeLink(1, CameraLinkState::Connected, r.now);
        r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
        TEST_ASSERT_FALSE_MESSAGE(r.truth.capturing(), "a returning camera took the token back");
        TEST_ASSERT_EQUAL_STRING("FRNT PHO READY", r.elements().status);
    }
}

static void the_capture_token_outranks_a_warning_for_its_window()
{
    // The one exception to the warning order, in which a warning outranks the
    // state; the reasoning is at the branch that enforces it, in
    // OsdFormatter::state().
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.report(CameraTelemetry::Field::Storage, (uint32_t)CameraStorage::Full);
    TEST_ASSERT_EQUAL_STRING("FRNT CARD FULL", r.elements().status);

    r.stillDelivered();
    TEST_ASSERT_EQUAL_STRING("FRNT PHO SHOT", r.elements().status);

    // And the warning is still there when the window closes -- displaced, not
    // cleared.
    r.now += CameraTruth::kCaptureLatchMs;
    r.pump();
    TEST_ASSERT_EQUAL_STRING("FRNT CARD FULL", r.elements().status);
}

static void the_token_follows_the_decision_not_the_mode_at_acknowledgement()
{
    // CameraPump applies telemetry BEFORE it drains outcomes, so a mode report
    // arriving in the pass that carries the acknowledgement has already
    // overwritten mode_ by the time the outcome is read. Reading the mode there
    // would answer a question about a different instant than the one the press
    // was decided at -- the press-to-ack round trip is 90-180 ms for the write
    // plus the answer, and the Nano reports status at ~9.9 Hz, so a report fits
    // inside it. Both halves below queue the report and the ack into ONE pass,
    // which is exactly that race.

    // A still the camera ACKNOWLEDGED -- the acknowledgement is the proof the
    // capture happened -- with the dial turned to Video in the same pass. The
    // token must still show.
    Rig p;
    p.fresh(CameraMode::Photo, false);
    TEST_ASSERT_EQUAL(RecordDecision::Still, p.actions.record(p.now));
    p.drv.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    p.drv.ack();
    p.pump();
    TEST_ASSERT_TRUE_MESSAGE(p.truth.capturing(),
                             "a mode moving before the ack lost an acknowledged capture");

    // The reverse, and the one a pilot would see: a CLIP start whose ack lands
    // after a Photo report. capturing outranks everything below OFFLINE in
    // element 1, so arming here would print PHO SHOT for a press that was not
    // a capture at all.
    Rig v;
    v.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::Start, v.actions.record(v.now));
    v.drv.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    v.drv.ack();
    v.pump();
    TEST_ASSERT_FALSE_MESSAGE(v.truth.capturing(),
                              "a video start acknowledged in Photo armed the capture latch");
    // The camera says Photo, so Photo is what element 1 reads -- the point is
    // that it is the mode's idle token and not the capture transient.
    TEST_ASSERT_EQUAL_STRING("FRNT PHO READY", v.elements().status);
}

static void a_video_press_is_rec_and_never_the_capture_token()
{
    Rig r;
    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::Start, r.actions.record(r.now));
    r.drv.ack();
    r.pump();
    TEST_ASSERT_FALSE_MESSAGE(r.truth.capturing(), "a video start armed the capture latch");
    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL_STRING("FRNT REC 00:00", r.elements().status);
}

static void silence_ages_into_stale_then_lost_and_rec_never_lingers()
{
    Rig r;
    r.fresh(CameraMode::Video, true);
    r.report(CameraTelemetry::Field::RecordingSeconds, 42);
    r.report(CameraTelemetry::Field::BatteryPercent, 80);
    TEST_ASSERT_EQUAL(CameraTruthState::Rec, r.truth.state());

    r.now += CameraTruth::kStaleMs; // exactly at the bound: still fresh
    r.pump();
    TEST_ASSERT_EQUAL(CameraTruthState::Rec, r.truth.state());

    r.now += 1;
    r.pump();
    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::CamStale, r.truth.state(), "3 s of silence is CAM STALE");
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recordingSeconds().valid, "the timer survived the stale bound");
    TEST_ASSERT_FALSE(r.truth.batteryPercent().valid);
    TEST_ASSERT_TRUE_MESSAGE(r.truth.recording().valid, "recording is not a live field at 3 s");

    r.now += CameraTruth::kLostMs;
    r.pump();
    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::CamLost, r.truth.state(), "10 s of silence is CAM LOST");
    TEST_ASSERT_FALSE(r.truth.recording().valid);
    TEST_ASSERT_FALSE(r.truth.mode().valid);
}

static void a_disconnect_is_lost_at_once_and_a_reconnect_starts_over()
{
    Rig r;
    r.fresh(CameraMode::Video, true);
    r.truth.observeLink(1, CameraLinkState::Idle, r.now);
    TEST_ASSERT_EQUAL(CameraTruthState::CamLost, r.truth.state());
    TEST_ASSERT_FALSE(r.truth.recording().valid);

    r.truth.observeLink(1, CameraLinkState::Connecting, r.now);
    TEST_ASSERT_EQUAL(CameraTruthState::Connecting, r.truth.state());
    r.truth.observeLink(1, CameraLinkState::Connected, r.now);
    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Connecting, r.truth.state(),
                              "a fresh connection is CONNECTING until the camera speaks");
}

static void no_camera_is_cam_off()
{
    Rig r;
    r.truth.observeLink(0, CameraLinkState::Idle, r.now);
    TEST_ASSERT_EQUAL(CameraTruthState::CamOff, r.truth.state());
}

// ---- REC STOP is the camera's stop, never a lost camera ---------------------

static void a_camera_that_stops_by_itself_raises_rec_stop()
{
    Rig r;
    r.fresh(CameraMode::Video, true);
    r.report(CameraTelemetry::Field::Recording, 0); // card full, body button: the camera stopped
    TEST_ASSERT_TRUE(r.truth.recStop());
    TEST_ASSERT_TRUE(r.view().warnings & osdWarningBit(OsdWarning::RecStop));
    TEST_ASSERT_EQUAL_STRING("FRNT REC STOP", r.elements().status);
}

static void a_stop_the_bridge_delivered_is_not_rec_stop()
{
    Rig r;
    r.fresh(CameraMode::Video, true);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.record(r.now));
    r.drv.ack();
    r.pump(); // the acknowledgement anchors it
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(), "the bridge's own stop was reported as the camera's");
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", r.elements().status);
}

static void a_still_recording_report_between_the_stop_and_the_camera_keeps_the_anchor()
{
    // The freshness poll re-reports "recording" every second, and the camera
    // reports its stop a few hundred ms after acknowledging it. The reports in
    // that gap say nothing new, and must not turn the bridge's own stop into
    // the camera's (bench 2026-09-06).
    Rig r;
    r.fresh(CameraMode::Video, true);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.record(r.now));
    r.drv.ack();
    r.pump();
    r.report(CameraTelemetry::Field::Recording, 1); // still recording: the poll, mid-gap
    r.report(CameraTelemetry::Field::Recording, 1);
    r.report(CameraTelemetry::Field::Recording, 0); // and now it has stopped
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(), "a repeated 'still recording' cleared the anchor");
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", r.elements().status);
}

static void a_recording_the_camera_starts_again_supersedes_the_old_stop()
{
    // The transition still clears it: a new recording is a new anchor.
    Rig r;
    r.fresh(CameraMode::Video, true);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.record(r.now));
    r.drv.ack();
    r.pump();
    r.report(CameraTelemetry::Field::Recording, 0);
    r.report(CameraTelemetry::Field::Recording, 1); // recording again
    r.report(CameraTelemetry::Field::Recording, 0); // and this stop is the camera's
    TEST_ASSERT_TRUE(r.truth.recStop());
}

static void a_camera_that_vanished_while_recording_is_offline_never_rec_stop()
{
    // The rule that must be a test and not a comment.
    Rig r;
    r.fresh(CameraMode::Video, true);
    r.truth.observeLink(1, CameraLinkState::Idle, r.now);
    TEST_ASSERT_FALSE(r.truth.recStop());
    TEST_ASSERT_EQUAL(CameraTruthState::CamLost, r.truth.state());
    const OsdElements e = r.elements();
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", e.status);

    // And a camera that fell silent while recording: OFFLINE, not REC STOP.
    Rig s;
    s.fresh(CameraMode::Video, true);
    s.now += CameraTruth::kLostMs + 1;
    s.pump();
    TEST_ASSERT_FALSE(s.truth.recStop());
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", s.elements().status);
}

static void an_unacknowledged_stop_does_not_anchor()
{
    // Refused or failed is not delivered (REC STOP compares against the last
    // command delivered), so a camera that then stops is still the camera
    // stopping.
    Rig r;
    r.fresh(CameraMode::Video, true);
    r.actions.record(r.now);
    r.drv.outcomePending = true;
    r.drv.outcome = CameraCommandOutcome::Failed;
    r.pump();
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_TRUE(r.truth.recStop());
}

static void a_delivered_mode_command_clears_rec_stop_and_a_lost_one_does_not()
{
    // Any delivered command is the pilot's acknowledgement, Mode too.
    Rig r;
    r.fresh(CameraMode::Video, true);
    r.report(CameraTelemetry::Field::Recording, 0); // the camera stopped by itself
    TEST_ASSERT_TRUE(r.truth.recStop());

    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    r.drv.ack(CameraCommandOutcome::Failed); // sent, never acknowledged
    r.pump();
    TEST_ASSERT_TRUE_MESSAGE(r.truth.recStop(), "a lost Mode command cleared REC STOP");

    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    r.drv.ack();
    r.pump();
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(), "a delivered Mode command left REC STOP up");
}

// ---- OFFLINE at the boundary (native half) ----------------------------------

static void connecting_stale_lost_and_no_camera_all_read_offline_with_media_blank()
{
    Rig r;
    // CONNECTING
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", r.elements().status);
    TEST_ASSERT_EQUAL_STRING("", r.elements().media);

    // CAM STALE, with a timer and media that were showing a moment ago
    r.fresh(CameraMode::Video, true);
    r.report(CameraTelemetry::Field::RecordingSeconds, 65);
    r.report(CameraTelemetry::Field::BatteryPercent, 72);
    r.report(CameraTelemetry::Field::RemainingVideoSeconds, 42 * 60);
    TEST_ASSERT_EQUAL_STRING("FRNT REC 01:05", r.elements().status);
    TEST_ASSERT_EQUAL_STRING("BAT 72% 42MIN", r.elements().media);
    r.now += CameraTruth::kStaleMs + 1;
    r.pump();
    TEST_ASSERT_EQUAL(CameraTruthState::CamStale, r.truth.state());
    TEST_ASSERT_EQUAL_STRING_MESSAGE("FRNT OFFLINE", r.elements().status, "a stale timer stayed visible");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", r.elements().media, "stale media stayed visible");

    // CAM LOST
    r.now += CameraTruth::kLostMs;
    r.pump();
    TEST_ASSERT_EQUAL(CameraTruthState::CamLost, r.truth.state());
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", r.elements().status);
    TEST_ASSERT_EQUAL_STRING("", r.elements().media);

    // No camera paired: OFFLINE alone, no name.
    OsdView v;
    CameraTruth none;
    none.observeLink(0, CameraLinkState::Idle, 0);
    cameraOsdView(none, nullptr, v);
    OsdElements e;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("OFFLINE", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
}

// ---- Camera-native warnings only --------------------------------------------

static void a_low_level_is_shown_and_the_bridge_raises_no_warning_of_its_own()
{
    // The bridge defines no threshold, configures none and derives none: a
    // camera that reports a level without a warning shows the level and no
    // warning.
    Rig r;
    r.fresh(CameraMode::Video, false);
    r.report(CameraTelemetry::Field::BatteryPercent, 1);
    r.report(CameraTelemetry::Field::RemainingVideoSeconds, 60);
    const OsdView v = r.view();
    TEST_ASSERT_TRUE(v.batteryValid);
    TEST_ASSERT_EQUAL_UINT8(1, v.batteryPercent);
    TEST_ASSERT_TRUE(v.capacity.valid);
    TEST_ASSERT_EQUAL_UINT32(1, v.capacity.value);
    TEST_ASSERT_EQUAL_MESSAGE(0, v.warnings, "the bridge compared a level against a number it chose");
}

static void storage_full_is_card_full_and_removed_is_cam_err()
{
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.report(CameraTelemetry::Field::Storage, (uint32_t)CameraStorage::Full);
    TEST_ASSERT_EQUAL_STRING("FRNT CARD FULL", r.elements().status);
    r.report(CameraTelemetry::Field::Storage, (uint32_t)CameraStorage::Removed);
    TEST_ASSERT_EQUAL(CameraTruthState::CamErr, r.truth.state());
    TEST_ASSERT_EQUAL_STRING("FRNT CAM ERR", r.elements().status);
    TEST_ASSERT_TRUE_MESSAGE(r.truth.commandable(),
                             "a storage error blocked commands; it is a warning only");
}

static void a_record_reaches_a_camera_reporting_a_storage_error()
{
    // Telemetry is not an input to the control algorithm, so a
    // camera reporting CAM ERR is still commanded; the camera decides.
    Rig r;
    CameraMode t;
    r.fresh(CameraMode::Video, false);
    r.report(CameraTelemetry::Field::Storage, (uint32_t)CameraStorage::Error);
    TEST_ASSERT_EQUAL(CameraTruthState::CamErr, r.truth.state());
    TEST_ASSERT_EQUAL(RecordDecision::Start, recordDecision(r.truth, false));
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, r.modes, false, t));
}

static void capacity_follows_the_mode()
{
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.report(CameraTelemetry::Field::RemainingPhotos, 130);
    r.report(CameraTelemetry::Field::RemainingVideoSeconds, 42 * 60);
    TEST_ASSERT_EQUAL_STRING("130PH", r.elements().media);
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    TEST_ASSERT_EQUAL_STRING("42MIN", r.elements().media);
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", r.elements().status);

    // In a mode the bridge does not operate the capacity is BLANK -- not the
    // last canonical mode's figure carried over, which would be a stale value
    // presented as confirmed telemetry, which is never allowed. Both figures
    // are still valid and fresh here; neither unit describes OTH.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_EQUAL_STRING("FRNT OTH", r.elements().status);
    TEST_ASSERT_EQUAL_STRING("", r.elements().media);

    // Burst shows the camera's photo count, in Photo's format.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Burst);
    TEST_ASSERT_EQUAL_STRING("FRNT BST READY", r.elements().status);
    TEST_ASSERT_EQUAL_STRING("130PH", r.elements().media);
}

// ---- Record by mode (native half) -------------------------------------------

static void record_starts_or_stops_by_the_cameras_word_not_the_switch()
{
    Rig r;
    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::Start, r.actions.record(r.now));
    TEST_ASSERT_EQUAL(RecordDecision::Start, r.drv.lastDecision);
    r.drv.ack();
    r.pump();

    // The camera confirms recording; the next press is a stop.
    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.record(r.now));
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.drv.lastDecision);
    r.drv.ack();
    r.pump();

    // Forced disagreement: the camera still says recording (the start on the
    // body), so the press is a stop again, never a blind toggle.
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.record(r.now));
}

static void record_in_photo_is_one_still_and_in_other_is_lost()
{
    Rig r;
    r.fresh(CameraMode::Photo, false);
    TEST_ASSERT_EQUAL(RecordDecision::Still, r.actions.record(r.now));
    TEST_ASSERT_EQUAL(RecordDecision::Still, r.drv.lastDecision);
    r.drv.ack();
    r.pump();

    // Record acts ONLY in Video, Photo and Burst. In any other mode the
    // activation is lost whatever the driver may know about that mode.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    const uint32_t before = r.actions.pressesLost();
    TEST_ASSERT_EQUAL(RecordDecision::None, r.actions.record(r.now));
    TEST_ASSERT_EQUAL_MESSAGE(before + 1, r.actions.pressesLost(),
                              "a press lost in OTH was not counted");
}

static void record_in_burst_is_one_shutter_press_and_shows_bst_shot()
{
    // A burst is ONE shutter press -- the camera runs
    // the burst it is set up for -- so the driver is told Still, and the
    // acknowledgement latches the capture token, which in Burst reads BST SHOT.
    Rig r;
    r.fresh(CameraMode::Burst, false);
    TEST_ASSERT_EQUAL(RecordDecision::Still, r.actions.record(r.now));
    TEST_ASSERT_EQUAL(RecordDecision::Still, r.drv.lastDecision);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sent);
    r.drv.ack();
    r.pump();
    TEST_ASSERT_EQUAL_STRING("FRNT BST SHOT", r.elements().status);

    // A camera reporting "recording" around its burst is not a recording the
    // bridge shows or stops: Burst is a photo mode (CameraTruth::inPhotoMode).
    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL(CameraTruthState::Photo, r.truth.state());

    r.now += CameraTruth::kCaptureLatchMs;
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_EQUAL_STRING("FRNT BST READY", r.elements().status);

    // A Switch's two edges: one burst on entering, nothing -- and nothing lost
    // -- on leaving.
    bool lost = true;
    TEST_ASSERT_EQUAL(RecordDecision::Still, recordEdgeDecision(r.truth, true, false, lost));
    TEST_ASSERT_FALSE(lost);
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_FALSE_MESSAGE(lost, "leaving a Burst switch counted a lost press");
}

static void the_driver_is_told_which_press_it_is_not_just_on_or_off()
{
    // The distinction the Nano needs: its still is 0x02/0x01 and its record
    // control is REFUSED in Photo. So Record's answer has to survive the call:
    // a bare sendShutter(true/false) serves only a camera that resolves the
    // press itself, as the GoPro does.
    //
    // Start and Still are the pair that matters: both are "shutter on", and
    // collapsing them is exactly the loss this interface exists to prevent.
    Rig r;
    r.fresh(CameraMode::Photo, false);
    TEST_ASSERT_EQUAL(RecordDecision::Still, r.actions.record(r.now));
    TEST_ASSERT_EQUAL_MESSAGE(RecordDecision::Still, r.drv.lastDecision,
                              "a Photo press must reach the driver as Still");
    r.drv.ack();
    r.pump();

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_EQUAL(RecordDecision::Start, r.actions.record(r.now));
    TEST_ASSERT_EQUAL_MESSAGE(RecordDecision::Start, r.drv.lastDecision,
                              "a Video start must not arrive as a still");
    r.drv.ack();
    r.pump();

    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.record(r.now));
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.drv.lastDecision);
}

static void a_press_during_a_pending_acknowledgement_or_while_unavailable_is_lost()
{
    Rig r;
    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::Start, r.actions.record(r.now));
    TEST_ASSERT_EQUAL_MESSAGE(RecordDecision::None, r.actions.record(r.now),
                              "a press during a pending acknowledgement was delivered");
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sent);
    r.drv.ack();
    r.pump();
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.drv.sent, "the lost press was delivered late");

    // Stale: lost. Recording state unknown: lost, never a blind toggle.
    r.now += CameraTruth::kStaleMs + 1;
    r.pump();
    TEST_ASSERT_EQUAL(RecordDecision::None, r.actions.record(r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sent);
    TEST_ASSERT_EQUAL_UINT32(2, r.actions.pressesLost());
}

// ---- Change Mode's five cases -----------------------------------------------

static void change_mode_follows_the_five_case_table()
{
    Rig r;
    r.fresh(CameraMode::Video, false);
    CameraMode t;
    const uint16_t V = cameraModeBit(CameraMode::Video), P = cameraModeBit(CameraMode::Photo),
                   O = cameraModeBit(CameraMode::Other);

    // Nothing enabled: nothing.
    TEST_ASSERT_FALSE(changeModeDecision(r.truth, 0, false, t));
    // One enabled and the camera is already in it: that mode again.
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    // One enabled, the camera in the other canonical mode: that one.
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);
    // Both enabled: the press sends the other one. Two modes, so this is a
    // swap, not a cycle -- Video to Photo and Photo back to Video.
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);

    // The camera is in a mode the bridge does not operate -- a timelapse or a
    // burst preset set on its body. The press sends the FIRST enabled mode in
    // the order Video, Photo, and that is the way back out of OTH.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);

    // OTHER IS NEVER A TARGET, even if a caller sets its bit. ConfigValidate
    // refuses such a mask (NotAPilotMode), and the walk here is bounded at the
    // canonical modes so the refusal is not the only thing standing in the way.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P | O, false, t));
    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Video, t, "a press targeted OTH");
    TEST_ASSERT_FALSE_MESSAGE(changeModeDecision(r.truth, O, false, t),
                              "Other alone was treated as an enabled mode");
    // A pending command loses the press.
    TEST_ASSERT_FALSE(changeModeDecision(r.truth, V | P, true, t));
}

static void change_mode_cycles_video_photo_burst_over_the_enabled_modes()
{
    // The Trigger's cycle is Video -> Photo -> Burst ->
    // Video, skipping a mode that is not enabled.
    Rig r;
    r.fresh(CameraMode::Video, false);
    CameraMode t;
    const uint16_t V = cameraModeBit(CameraMode::Video), P = cameraModeBit(CameraMode::Photo),
                   B = cameraModeBit(CameraMode::Burst);

    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Burst, t);
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Burst);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);

    // Photo disabled: two presses from Video visit Burst and Video.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Burst, t);
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Burst);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);

    // Photo and Burst: the other one.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, P | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Burst, t);

    // A camera in a canonical mode that is not enabled, or in OTH, gets the
    // first enabled mode in the order Video, Photo, Burst.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, P | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Burst, t);

    // Burst alone, camera already in it: Burst again, as for any one mode.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Burst);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Burst, t);
}

// ---- A Record SWITCH's two edges --------------------------------------------

static void a_record_switch_edge_never_reads_recording_state()
{
    Rig r;
    bool lost = false;

    // Video, camera says NOT recording. Entering starts, leaving stops.
    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::Start, recordEdgeDecision(r.truth, true, false, lost));
    TEST_ASSERT_FALSE(lost);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_FALSE(lost);

    // THE WHOLE POINT OF THE KIND: the camera now says it IS recording, and the
    // answers do not move. A Trigger would swap here, and recordDecision() is
    // asserted alongside so the divergence is the thing under test. A Record
    // Switch shall not inspect recording state.
    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL_MESSAGE(RecordDecision::Start,
                              recordEdgeDecision(r.truth, true, false, lost),
                              "a Switch's Enter was resolved against recording state");
    TEST_ASSERT_EQUAL(RecordDecision::Stop, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_EQUAL(RecordDecision::Stop, recordDecision(r.truth, false));

    // And with no recording state at all, where a Trigger is lost, the Switch
    // still acts: its intent is in the position, not in the camera's word.
    Rig r2;
    r2.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    TEST_ASSERT_EQUAL(RecordDecision::None, recordDecision(r2.truth, false));
    TEST_ASSERT_EQUAL(RecordDecision::Start, recordEdgeDecision(r2.truth, true, false, lost));
    TEST_ASSERT_FALSE(lost);
}

static void a_record_switch_in_photo_captures_entering_and_nothing_leaving()
{
    Rig r;
    bool lost = false;
    r.fresh(CameraMode::Photo, false);

    TEST_ASSERT_EQUAL(RecordDecision::Still, recordEdgeDecision(r.truth, true, false, lost));
    TEST_ASSERT_FALSE(lost);

    // Capture Stop has no camera operation in Photo. Nothing to send,
    // and -- the distinction that matters to the lost counter -- nothing lost.
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_FALSE_MESSAGE(lost, "Photo's Leave was counted as a lost command");
}

static void a_record_switch_edge_is_lost_in_other_and_while_unavailable()
{
    Rig r;
    bool lost = false;

    // A mode the bridge does not operate: both edges lost, and LOST is right --
    // the pilot asked for something.
    r.fresh(CameraMode::Other, false);
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, true, false, lost));
    TEST_ASSERT_TRUE(lost);
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_TRUE(lost);

    // A command already awaiting acknowledgement loses the edge.
    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, true, true, lost));
    TEST_ASSERT_TRUE(lost);

    // No confirmed mode at all: Record cannot tell which canonical mode it is
    // in, so the edge is lost rather than guessed.
    Rig r2;
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r2.truth, true, false, lost));
    TEST_ASSERT_TRUE(lost);
}

static void the_switch_edge_reaches_the_driver_and_photo_leave_costs_no_loss()
{
    Rig r;
    r.fresh(CameraMode::Video, false);

    TEST_ASSERT_EQUAL(RecordDecision::Start, r.actions.recordEdge(true, r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sent);
    r.drv.ack(CameraCommandOutcome::Acked);
    r.pump();

    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.recordEdge(false, r.now));
    TEST_ASSERT_EQUAL_UINT32(2, r.drv.sent);
    TEST_ASSERT_EQUAL_UINT32(0, r.actions.pressesLost());
    r.drv.ack(CameraCommandOutcome::Acked);
    r.pump();

    // Photo's Leave sends nothing and is not counted; a genuinely undeliverable
    // edge after it is.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_EQUAL(RecordDecision::None, r.actions.recordEdge(false, r.now));
    TEST_ASSERT_EQUAL_UINT32(2, r.drv.sent);
    TEST_ASSERT_EQUAL_UINT32(0, r.actions.pressesLost());

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_EQUAL(RecordDecision::None, r.actions.recordEdge(true, r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());
}

// The capture latch anchors on the DECISION, so a Switch's Enter in
// Photo lights PHO SHOT exactly as a Trigger's press does.
static void a_switch_enter_in_photo_arms_the_capture_latch()
{
    Rig r;
    r.fresh(CameraMode::Photo, false);
    TEST_ASSERT_EQUAL(RecordDecision::Still, r.actions.recordEdge(true, r.now));
    r.drv.ack(CameraCommandOutcome::Acked);
    r.pump();
    TEST_ASSERT_TRUE_MESSAGE(r.truth.capturing(),
                             "a delivered Switch capture did not arm the capture latch");
}

// ---- A Mode SELECTOR's region -----------------------------------------------

static void a_selector_region_is_explicit_and_never_suppressed()
{
    CameraMode t;
    bool lost;
    const uint16_t V = cameraModeBit(CameraMode::Video), P = cameraModeBit(CameraMode::Photo),
                   O = cameraModeBit(CameraMode::Other), all = kCameraCanonicalModeMask;
    // A confirmed profile driving every canonical mode, and one driving Video alone.
    const CameraProfile every(all, all, true), videoOnly(V, V, true);

    // Both enabled: the region entered names the mode, full stop.
    TEST_ASSERT_TRUE(selectorModeDecision(V | P, every, CameraMode::Video, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(selectorModeDecision(V | P, every, CameraMode::Photo, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);

    // ONE enabled mode, and BOTH regions command it -- the boundary
    // kept because it is the edge the control acts on.
    TEST_ASSERT_TRUE(selectorModeDecision(V, every, CameraMode::Photo, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(selectorModeDecision(V, every, CameraMode::Video, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(selectorModeDecision(P, every, CameraMode::Video, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);

    // Nothing enabled sends nothing; Other is never a target on either side.
    // Each of these is a lost press.
    TEST_ASSERT_FALSE(selectorModeDecision(0, every, CameraMode::Video, t, lost));
    TEST_ASSERT_TRUE(lost);
    TEST_ASSERT_FALSE(selectorModeDecision(O, every, CameraMode::Video, t, lost));
    TEST_ASSERT_TRUE(lost);
    TEST_ASSERT_FALSE(selectorModeDecision(V | P, every, CameraMode::Other, t, lost));
    TEST_ASSERT_TRUE(lost);
    // An unconfirmed profile lacks nothing, so no region is dead on it; it
    // drives nothing either, so the press is lost.
    TEST_ASSERT_FALSE(selectorModeDecision(V | P, CameraProfile(), CameraMode::Video, t, lost));
    TEST_ASSERT_TRUE(lost);

    // A region whose mode the camera does not provide is dead,
    // and that is not a lost press. The layout stays the enabled modes: a camera
    // providing one of two is not one enabled mode, so the live region still
    // names its own mode and only the other is dead...
    TEST_ASSERT_TRUE(selectorModeDecision(V | P, videoOnly, CameraMode::Video, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_FALSE(selectorModeDecision(V | P, videoOnly, CameraMode::Photo, t, lost));
    TEST_ASSERT_FALSE(lost);
    // ...and with one enabled mode the camera lacks, both regions are dead.
    TEST_ASSERT_FALSE(selectorModeDecision(P, videoOnly, CameraMode::Video, t, lost));
    TEST_ASSERT_FALSE(lost);
    TEST_ASSERT_FALSE(selectorModeDecision(P, videoOnly, CameraMode::Photo, t, lost));
    TEST_ASSERT_FALSE(lost);
}

static void a_selector_sends_the_region_the_camera_is_already_in()
{
    Rig r;
    r.fresh(CameraMode::Video, false);

    // The camera is already in the one enabled mode. A Trigger sends it again,
    // and so does the Selector (its region is explicit, never suppressed),
    // which is what makes it the way back from a mode changed on the camera's
    // own body.
    CameraMode t;
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, cameraModeBit(CameraMode::Video), false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(r.actions.setMode(&r.rec, r.modes, CameraMode::Video, r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sent);
}

static void a_selector_needs_no_confirmed_mode_but_still_needs_the_camera()
{
    // CameraTruthState::Ready -- connected and fresh, mode NOT yet known. The
    // camera has to have said something, or it is Connecting and the one-shot
    // rule makes it uncommandable for every kind alike; what this case is about
    // is the narrower state where the link is good and only the MODE is
    // missing.
    Rig r;
    CameraMode t;
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE(r.truth.mode().valid);
    TEST_ASSERT_TRUE(r.truth.commandable());

    // There a Mode Trigger is lost -- it has nothing to resolve against -- and
    // the Selector still commands, because it resolves against nothing.
    TEST_ASSERT_FALSE(changeModeDecision(r.truth, r.modes, false, t));
    TEST_ASSERT_TRUE(r.actions.setMode(&r.rec, r.modes, CameraMode::Photo, r.now));

    // The one-shot rule still applies: a command outstanding loses the region.
    TEST_ASSERT_FALSE(r.actions.setMode(&r.rec, r.modes, CameraMode::Video, r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());

    // And with no active record there is nothing to resolve the model against.
    r.drv.ack(CameraCommandOutcome::Acked);
    r.pump();
    TEST_ASSERT_FALSE(r.actions.setMode(nullptr, r.modes, CameraMode::Video, r.now));
    TEST_ASSERT_EQUAL_UINT32(2, r.actions.pressesLost());
}

// The dead region -- a canonical mode the active camera's model lacks --
// through CameraActions reads the record's model's profile. The dead region
// itself is pinned on the decision above; the profile here is Unknown's,
// unconfirmed: it lacks nothing and drives nothing, and the press is lost, not
// dead -- which is what the camera's card says (no note).
static void a_selector_region_on_an_unconfirmed_profile_is_lost_not_dead()
{
    Rig r;
    r.fresh(CameraMode::Video, false);
    r.rec.model = CameraModel::Unknown;
    const uint32_t sentBefore = r.drv.sent;

    TEST_ASSERT_FALSE(r.actions.setMode(&r.rec, r.modes, CameraMode::Photo, r.now));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(sentBefore, r.drv.sent, "an unconfirmed profile sent a command");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.actions.pressesLost(), "the press was not counted lost");
    TEST_ASSERT_EQUAL_UINT16(0, cameraModesLacked(CameraModel::Unknown));

    // A confirmed model's live region is a crossing like any other.
    r.rec.model = CameraModel::GoPro;
    TEST_ASSERT_TRUE(r.actions.setMode(&r.rec, r.modes, CameraMode::Video, r.now));
    TEST_ASSERT_EQUAL(CameraMode::Video, r.drv.lastMode);
}

static void change_mode_sends_the_target_and_a_refused_mode_is_lost()
{
    Rig r;
    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL(CameraCommand::Mode, r.drv.lastSent);
    TEST_ASSERT_EQUAL(CameraMode::Photo, r.drv.lastMode);
    r.drv.ack();
    r.pump();

    r.drv.refuseModes = true; // a mode this driver cannot set
    TEST_ASSERT_FALSE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());
}

// ---- The profile gates what Change Mode may target --------------------------

static void an_enabled_mode_this_release_cannot_drive_is_never_targeted()
{
    // A mask with Other's bit wrongly set beside the two canonical modes. The
    // press must never target it: a cycle that targets a mode it cannot drive
    // loses every press with no way back to Video, a dead-end seen on the
    // bench. Two things stand in the way of it: the profile intersection tested
    // here, and the enabled modes being masked to the three canonical ones,
    // which leaves no bit for Other.
    Rig r;
    r.modes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo) |
                         cameraModeBit(CameraMode::Other));
    r.fresh(CameraMode::Video, false);

    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Photo, r.drv.lastMode, "the press did not send Photo");
    r.drv.ack();
    r.pump();

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Video, r.drv.lastMode,
                              "the press targeted a mode this release cannot drive");
    r.drv.ack();
    r.pump();

    // And from a mode the bridge does not operate -- set on the camera body --
    // the press selects the first drivable one rather than being lost.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL(CameraMode::Video, r.drv.lastMode);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.actions.pressesLost(), "a press was lost to the filter");
}

static void an_expected_model_is_driven_only_to_the_modes_a_run_has_driven()
{
    // Change Mode over the Osmo Nano, an Expected model. The list is the
    // global modes narrowed to what the DUML path has demonstrated -- Video,
    // Photo and Burst -- whatever the mask says and whatever driver is wired
    // up: the gate is the RECORD's model. The dial's Slo-Mo, TimeLapse and
    // SuperNight are Other, which is never a target.
    Rig r;
    r.rec.model = CameraModel::OsmoNano;
    r.modes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo) |
                         cameraModeBit(CameraMode::Other));
    r.fresh(CameraMode::Video, false);

    TEST_ASSERT_TRUE_MESSAGE(r.actions.changeMode(&r.rec, r.modes, r.now),
                             "Change Mode was withheld from an Expected model");
    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Photo, r.drv.lastMode, "the press did not send Photo");
    r.drv.ack();
    r.pump();

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Video, r.drv.lastMode,
                              "the press targeted a mode no run has driven on the Nano");
    r.drv.ack();
    r.pump();

    // A mask naming only what the Nano cannot be driven to: the press is lost
    // and nothing is sent -- Expected did not populate the mask, evidence did.
    r.modes = cameraModeBit(CameraMode::Other);
    const uint32_t sentBefore = r.drv.sent;
    TEST_ASSERT_FALSE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(sentBefore, r.drv.sent, "a command was sent for an undriven mode");
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());

    // A record written by a later release parses and gets an unconfirmed
    // profile, not a fabricated one.
    r.rec.model = CameraModel::Unknown;
    r.modes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo));
    TEST_ASSERT_FALSE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL_UINT32(sentBefore, r.drv.sent);
}

static void a_profile_never_claims_to_drive_a_mode_the_camera_does_not_offer()
{
    // The one invariant between the two masks. An unconfirmed profile claims
    // nothing at all -- absence is never inferred, and an empty mask
    // with confirmed == false says "not established", not "offers nothing".
    const CameraModel kModels[] = {CameraModel::Unknown, CameraModel::GoPro,
                                   CameraModel::OsmoNano};
    for (uint8_t i = 0; i < sizeof kModels / sizeof kModels[0]; i++)
    {
        const CameraProfile &p = cameraProfileFor(kModels[i]);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE((uint16_t)(p.drivableModes & p.supportedModes),
                                         p.drivableModes,
                                         "a profile drives a mode it does not claim to support");
        if (!p.confirmed)
        {
            TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, p.supportedModes,
                                             "an unconfirmed profile claimed a supported mode");
            TEST_ASSERT_EQUAL_UINT16(0, p.drivableModes);
        }
        // What the Setup page notes: none of these three models lacks a
        // canonical mode, and an unconfirmed profile lacks nothing: "not
        // established" is never read as absence.
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, cameraModesLacked(kModels[i]),
                                         "a listed model lacks a mode, or an unconfirmed one lacks any");
        // NO PROFILE CLAIMS Other, in either mask. It is not a mode a camera can
        // be driven to or a model can be said to offer -- it is the bridge's
        // name for everywhere else, and a bit set for it here
        // would make it enableable and targetable through the intersection
        // above.
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, (uint16_t)(p.supportedModes & cameraModeBit(CameraMode::Other)),
                                         "a profile claimed OTH as a supported mode");
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, (uint16_t)(p.drivableModes & cameraModeBit(CameraMode::Other)),
                                         "a profile claimed OTH as a drivable mode");
    }
    // The GoPro's own entry, which is what the bench runs against.
    const CameraProfile &g = cameraProfileFor(CameraModel::GoPro);
    TEST_ASSERT_TRUE(g.confirmed);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(kCameraCanonicalModeMask, g.supportedModes,
                                     "the GoPro offers the three canonical modes");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(kCameraCanonicalModeMask, g.drivableModes,
                                     "the GoPro drives the three canonical modes");

    // The Nano's: confirmed, and the masks say what the bench drove, not what
    // Expected might be taken to imply.
    const CameraProfile &n = cameraProfileFor(CameraModel::OsmoNano);
    TEST_ASSERT_TRUE(n.confirmed);
    TEST_ASSERT_EQUAL_UINT16(kCameraCanonicalModeMask, n.supportedModes);
    TEST_ASSERT_EQUAL_UINT16(kCameraCanonicalModeMask, n.drivableModes);
}

// No model is Verified until its qualification suite has passed, and a
// record from a release this one does not know is not a supported model.
static void no_model_is_verified_and_an_unknown_one_is_unsupported()
{
    TEST_ASSERT_TRUE(cameraSupportFor(CameraModel::GoPro) == CameraSupport::Expected);
    TEST_ASSERT_TRUE(cameraSupportFor(CameraModel::OsmoNano) == CameraSupport::Expected);
    TEST_ASSERT_TRUE(cameraSupportFor(CameraModel::Unknown) == CameraSupport::Unsupported);
}

// CameraPump.h's composed pass, which is what every caller runs -- so the
// sequence is pinned here once instead of being re-derived at each call site,
// where copies drift apart. It carries a camera the way RUN does: selection,
// the Connected event that commits the slot, a status report, then silence
// ageing through the stale and lost thresholds. Drop any of the pass's inputs
// and this stops at CamOff or stops ageing; that is what it is here to catch.
// A value's provenance travels WITH IT. The Nano has two frames carrying the
// same three OSD media fields at 9.9 Hz and ~46 Hz, and the 2026-09-08 bench
// run rendered `0PH` with 3028 photos in hand and no way to say which of them
// said zero. Asking the driver afterwards cannot answer that -- by the time the
// question is put, the other source has pushed again. So the source rides in
// the telemetry and is kept beside the value it belongs to.
void a_value_carries_the_source_that_reported_it()
{
    Rig r;
    r.report(CameraTelemetry::Field::RemainingPhotos, 3028, 2);
    TEST_ASSERT_TRUE(r.truth.remainingPhotos().valid);
    TEST_ASSERT_EQUAL_UINT32(3028, r.truth.remainingPhotos().value);
    TEST_ASSERT_EQUAL_UINT8(2, r.truth.remainingPhotos().source);

    // A driver with one source says nothing, and nothing is what is stored --
    // not an invented first source (unsupported information stays unknown, in
    // the small).
    r.report(CameraTelemetry::Field::BatteryPercent, 97);
    TEST_ASSERT_EQUAL_UINT8(0, r.truth.batteryPercent().source);
}

// The case the instrument exists for: the same field, reported again by the
// OTHER source. The provenance must move with the value rather than latch on
// the first one seen -- a stamp that kept saying `2` while the status frame was
// supplying the figure would attribute the handover's own artifact to the
// stream that had gone quiet, which is the exact wrong answer.
void a_later_value_from_another_source_takes_the_provenance_with_it()
{
    Rig r;
    r.report(CameraTelemetry::Field::RemainingPhotos, 3028, 2); // parameter push
    r.report(CameraTelemetry::Field::RemainingPhotos, 0, 1);    // status frame
    TEST_ASSERT_EQUAL_UINT32(0, r.truth.remainingPhotos().value);
    TEST_ASSERT_EQUAL_UINT8(1, r.truth.remainingPhotos().source);

    // Each field is tracked on its own: a mode still held by the parameter
    // stream is not repainted by a capacity that changed hands.
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo, 2);
    TEST_ASSERT_EQUAL_UINT8(2, r.truth.mode().source);
    TEST_ASSERT_EQUAL_UINT8(1, r.truth.remainingPhotos().source);
}

void the_composed_pass_carries_a_camera_from_selection_through_to_cam_lost()
{
    FakeDriver drv;
    CameraDrivers drivers;
    CameraScan scan(drivers);
    CameraSet set(scan, 30000);
    ActiveCamera active(set, drivers);
    CameraTruth truth;
    CameraActions actions(active, truth);
    drivers.add(drv);

    const uint8_t bond[kCameraBondBytes] = {1, 2, 3, 4, 5, 6, 1};
    TEST_ASSERT_EQUAL_UINT8(1, set.add(CameraModel::GoPro, bond, sizeof bond, "Bench", "FRNT"));
    active.begin();
    uint32_t now = 1000;
    auto pass = [&]() {
        hearAll(scan, set, now);
        cameraUpdate(active, actions, truth, now, /*binding=*/false);
    };

    // Selection, then the Connected event -- the product's own order, so the
    // pass under test is entered the way RUN enters it.
    drv.ls = CameraLinkState::Idle;
    pass();
    drv.ls = CameraLinkState::Connected;
    drv.event = CameraLinkEvent::Connected;
    drv.eventPending = true;
    pass();
    TEST_ASSERT_EQUAL_UINT8(1, active.activeSlot());

    drv.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    drv.report(CameraTelemetry::Field::Recording, 0);
    pass();
    TEST_ASSERT_EQUAL(CameraTruthState::Video, truth.state());

    // Nothing further from the camera. Only the ageing call can move this.
    now += CameraTruth::kStaleMs + 1;
    pass();
    TEST_ASSERT_EQUAL(CameraTruthState::CamStale, truth.state());

    now += CameraTruth::kLostMs;
    pass();
    TEST_ASSERT_EQUAL(CameraTruthState::CamLost, truth.state());
}

// ---- A bind: the truth is not frozen across a camera change -----------------

namespace
{

// The bind, as this pass sees it. Pairing is a device object and is not built
// here; what the test drives is the two things a bind does to the pass --
// Pairing::start() disconnects the held camera and leaves it active, and
// persist() adopts the newly bound slot -- with `binding` true for every
// pass in between, which is what cameraService does with Pairing::busy().
struct BindRig
{
    FakeDriver gopro;
    FakeDriver nano;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    ActiveCamera active;
    CameraTruth truth;
    CameraActions actions;
    uint32_t now;

    BindRig()
        : gopro(CameraModel::GoPro), nano(CameraModel::OsmoNano), drivers(), scan(drivers), set(scan, 30000),
          active(set, drivers), truth(), actions(active, truth), now(1000)
    {
        (void)drivers.add(gopro);
        (void)drivers.add(nano);
        // A FakeDriver is born Connected, which for camera 2 would make the
        // bind's own transition a no-op and its assertion vacuous.
        nano.ls = CameraLinkState::Idle;
    }

    void pass(bool binding)
    {
        hearAll(scan, set, now);
        cameraUpdate(active, actions, truth, now, binding);
    }

    // Camera 1 selected, held and reporting: the state every bind starts from.
    void aCameraReporting()
    {
        const uint8_t bond[kCameraBondBytes] = {1, 2, 3, 4, 5, 6, 1};
        TEST_ASSERT_EQUAL_UINT8(1, set.add(CameraModel::GoPro, bond, sizeof bond, "Camera 1", "CAM1"));
        active.begin();
        gopro.ls = CameraLinkState::Idle;
        pass(false);
        gopro.ls = CameraLinkState::Connected;
        gopro.event = CameraLinkEvent::Connected;
        gopro.eventPending = true;
        pass(false);
        TEST_ASSERT_EQUAL_UINT8(1, active.activeSlot());

        gopro.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
        gopro.report(CameraTelemetry::Field::Recording, 0);
        gopro.report(CameraTelemetry::Field::BatteryPercent, 80);
        pass(false);
        TEST_ASSERT_EQUAL(CameraTruthState::Video, truth.state());
        TEST_ASSERT_TRUE(truth.batteryPercent().valid);
    }

    // A second camera in the set, in slot 2.
    void addCamera2()
    {
        const uint8_t other[kCameraBondBytes] = {9, 8, 7, 6, 5, 4, 1};
        TEST_ASSERT_EQUAL_UINT8(2, set.add(CameraModel::OsmoNano, other, sizeof other, "Camera 2", "CAM2"));
    }

    // Pairing::start: camera 2 enters the set, and the held camera is released
    // for the radio but stays the active one until the bind persists.
    void release()
    {
        addCamera2();
        gopro.disconnect();
    }

    void releaseForBind()
    {
        release();
        pass(true);
    }

    // A whole bind of camera 2, holding the radio for `ms`.
    void bindCamera2(uint32_t ms)
    {
        releaseForBind();

        now += ms; // the bind itself: a connect, a subscribe, a registration
        pass(true);

        nano.ls = CameraLinkState::Connected; // the camera answered: bound
        active.adopt(2);                      // Pairing::persist: now active
        pass(true);                           // the pass the bind ends on
        pass(false);
        TEST_ASSERT_EQUAL_UINT8(2, active.activeSlot());
    }
};

} // namespace

// What the card reads while the bind runs: the camera it still names has been
// released for the radio, and that is not a held camera.
static void a_released_camera_reads_as_not_held_while_the_bind_runs()
{
    BindRig r;
    r.aCameraReporting();
    r.releaseForBind();

    TEST_ASSERT_EQUAL(CameraTruthState::CamLost, r.truth.state());
    TEST_ASSERT_EQUAL_UINT8(1, r.active.activeSlot()); // still named, not yet replaced
}

// The reading that cost a bench evening: a camera that has said nothing read as
// CAM LOST -- "Connected, camera silent" -- which was then taken as proof it had
// reported once and gone quiet.
static void a_newly_bound_camera_that_has_said_nothing_is_connecting_not_lost()
{
    BindRig r;
    r.aCameraReporting();
    r.bindCamera2(CameraTruth::kLostMs + 1);

    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Connecting, r.truth.state(),
                              "the released camera's reports were carried onto the bound one");
    TEST_ASSERT_FALSE(r.truth.batteryPercent().valid);
}

// The same carry-over, seen before it ages: the released camera's live fields
// shown as the newly bound camera's, which is what reaches the OSD.
static void a_newly_bound_camera_does_not_wear_the_released_cameras_reports()
{
    BindRig r;
    r.aCameraReporting();
    r.bindCamera2(1000); // a bind shorter than the stale window

    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Connecting, r.truth.state(),
                              "camera 2 was shown in camera 1's mode");
    TEST_ASSERT_FALSE_MESSAGE(r.truth.batteryPercent().valid,
                              "camera 2 was shown camera 1's battery");
    TEST_ASSERT_FALSE(r.truth.mode().valid);
}

// The case the link edge alone cannot catch. Pairing::persist() calls
// active_.adopt() inside the same gPairing.update() that drained the bind's
// Connected event, so if the released camera's Idle was never seen on its own
// pass, the active driver goes straight from camera 1 Connected to camera 2
// Connected and there IS no edge. Keyed to the slot, the truth resets anyway --
// which is the difference between closing this defect and closing one path to
// it. Switch Camera reaches the same shape.
static void a_camera_change_with_no_link_edge_still_resets_the_truth()
{
    BindRig r;
    r.aCameraReporting();
    TEST_ASSERT_TRUE(r.truth.batteryPercent().valid);

    r.addCamera2();

    // No disconnect(), so camera 1's link never drops in a pass the truth sees:
    // camera 2 is already up when the adoption lands.
    r.nano.ls = CameraLinkState::Connected;
    r.active.adopt(2);
    r.pass(true);

    TEST_ASSERT_EQUAL_UINT8(2, r.active.activeSlot());
    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Connecting, r.truth.state(),
                              "camera 2 inherited camera 1's reports with no link edge to see");
    TEST_ASSERT_FALSE_MESSAGE(r.truth.batteryPercent().valid,
                              "camera 2 was shown camera 1's battery");
    TEST_ASSERT_FALSE(r.truth.mode().valid);
}

// Switch Camera runs in the controls, after this pass's cameraUpdate() and
// before the OSD is composed. The pass's settle step (cameraStackSettle)
// observes it, leaving the composer nothing but the new camera with no facts.
static void a_switch_is_seen_by_the_truth_before_the_next_pass()
{
    BindRig r;
    r.aCameraReporting();
    r.addCamera2();
    r.pass(false); // camera 2 heard inside the window: a switch target

    r.active.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(2, r.active.activeSlot());
    TEST_ASSERT_EQUAL(CameraTruthState::Video, r.truth.state()); // the hole, before the call

    cameraObserveActive(r.active, r.truth, r.now);
    TEST_ASSERT_FALSE_MESSAGE(cameraFactsValid(r.truth.state()), "camera 2 was shown camera 1's state");
    TEST_ASSERT_FALSE(r.truth.batteryPercent().valid);
    OsdView v;
    cameraOsdView(r.truth, r.set.bySlot(r.active.activeSlot()), v);
    TEST_ASSERT_TRUE(v.offline);
}

// The same for a removal of the active camera from the Cameras tab, which the
// Setup service applies after cameraUpdate() too.
static void removing_the_active_camera_is_seen_by_the_truth_at_once()
{
    BindRig r;
    r.aCameraReporting();

    r.active.clearActive();
    TEST_ASSERT_EQUAL(CameraTruthState::Video, r.truth.state()); // the hole, before the call
    cameraObserveActive(r.active, r.truth, r.now);
    TEST_ASSERT_EQUAL(CameraTruthState::CamOff, r.truth.state());
    TEST_ASSERT_FALSE(r.truth.batteryPercent().valid);
}

// And for a bind's release: Pairing::start() disconnects the held
// camera from the Setup service, after cameraUpdate(), the same way.
static void a_binds_release_is_seen_by_the_truth_at_once()
{
    BindRig r;
    r.aCameraReporting();

    r.release();
    TEST_ASSERT_EQUAL(CameraTruthState::Video, r.truth.state()); // the hole, before the call
    cameraObserveActive(r.active, r.truth, r.now);
    TEST_ASSERT_FALSE(cameraFactsValid(r.truth.state()));
    TEST_ASSERT_FALSE(r.truth.batteryPercent().valid);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_held_camera_that_has_said_nothing_is_connecting);
    RUN_TEST(reports_give_video_photo_and_rec_from_the_camera_not_the_press);
    RUN_TEST(the_encoding_a_still_capture_raises_is_not_a_recording);
    RUN_TEST(a_camera_that_has_not_reported_a_mode_claims_none);
    RUN_TEST(the_capture_token_is_anchored_on_the_ack_and_not_on_the_press);
    RUN_TEST(a_second_delivered_press_restarts_the_capture_window);
    RUN_TEST(losing_the_camera_clears_the_capture_and_it_does_not_come_back);
    RUN_TEST(the_capture_token_outranks_a_warning_for_its_window);
    RUN_TEST(a_video_press_is_rec_and_never_the_capture_token);
    RUN_TEST(the_token_follows_the_decision_not_the_mode_at_acknowledgement);
    RUN_TEST(silence_ages_into_stale_then_lost_and_rec_never_lingers);
    RUN_TEST(a_disconnect_is_lost_at_once_and_a_reconnect_starts_over);
    RUN_TEST(no_camera_is_cam_off);
    RUN_TEST(a_camera_that_stops_by_itself_raises_rec_stop);
    RUN_TEST(a_stop_the_bridge_delivered_is_not_rec_stop);
    RUN_TEST(a_still_recording_report_between_the_stop_and_the_camera_keeps_the_anchor);
    RUN_TEST(a_recording_the_camera_starts_again_supersedes_the_old_stop);
    RUN_TEST(a_camera_that_vanished_while_recording_is_offline_never_rec_stop);
    RUN_TEST(an_unacknowledged_stop_does_not_anchor);
    RUN_TEST(a_delivered_mode_command_clears_rec_stop_and_a_lost_one_does_not);
    RUN_TEST(connecting_stale_lost_and_no_camera_all_read_offline_with_media_blank);
    RUN_TEST(a_low_level_is_shown_and_the_bridge_raises_no_warning_of_its_own);
    RUN_TEST(storage_full_is_card_full_and_removed_is_cam_err);
    RUN_TEST(a_record_reaches_a_camera_reporting_a_storage_error);
    RUN_TEST(capacity_follows_the_mode);
    RUN_TEST(record_starts_or_stops_by_the_cameras_word_not_the_switch);
    RUN_TEST(record_in_photo_is_one_still_and_in_other_is_lost);
    RUN_TEST(record_in_burst_is_one_shutter_press_and_shows_bst_shot);
    RUN_TEST(the_driver_is_told_which_press_it_is_not_just_on_or_off);
    RUN_TEST(a_press_during_a_pending_acknowledgement_or_while_unavailable_is_lost);
    RUN_TEST(a_record_switch_edge_never_reads_recording_state);
    RUN_TEST(a_record_switch_in_photo_captures_entering_and_nothing_leaving);
    RUN_TEST(a_record_switch_edge_is_lost_in_other_and_while_unavailable);
    RUN_TEST(the_switch_edge_reaches_the_driver_and_photo_leave_costs_no_loss);
    RUN_TEST(a_switch_enter_in_photo_arms_the_capture_latch);
    RUN_TEST(a_selector_region_is_explicit_and_never_suppressed);
    RUN_TEST(a_selector_sends_the_region_the_camera_is_already_in);
    RUN_TEST(a_selector_needs_no_confirmed_mode_but_still_needs_the_camera);
    RUN_TEST(change_mode_follows_the_five_case_table);
    RUN_TEST(change_mode_cycles_video_photo_burst_over_the_enabled_modes);
    RUN_TEST(change_mode_sends_the_target_and_a_refused_mode_is_lost);
    RUN_TEST(a_selector_region_on_an_unconfirmed_profile_is_lost_not_dead);
    RUN_TEST(an_enabled_mode_this_release_cannot_drive_is_never_targeted);
    RUN_TEST(an_expected_model_is_driven_only_to_the_modes_a_run_has_driven);
    RUN_TEST(a_profile_never_claims_to_drive_a_mode_the_camera_does_not_offer);
    RUN_TEST(a_value_carries_the_source_that_reported_it);
    RUN_TEST(a_later_value_from_another_source_takes_the_provenance_with_it);
    RUN_TEST(the_composed_pass_carries_a_camera_from_selection_through_to_cam_lost);
    RUN_TEST(a_released_camera_reads_as_not_held_while_the_bind_runs);
    RUN_TEST(a_newly_bound_camera_that_has_said_nothing_is_connecting_not_lost);
    RUN_TEST(a_newly_bound_camera_does_not_wear_the_released_cameras_reports);
    RUN_TEST(a_camera_change_with_no_link_edge_still_resets_the_truth);
    RUN_TEST(a_switch_is_seen_by_the_truth_before_the_next_pass);
    RUN_TEST(removing_the_active_camera_is_seen_by_the_truth_at_once);
    RUN_TEST(a_binds_release_is_seen_by_the_truth_at_once);
    RUN_TEST(no_model_is_verified_and_an_unknown_one_is_unsupported);
    return UNITY_END();
}
