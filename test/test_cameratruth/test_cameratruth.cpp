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
struct FakeDriver : public CameraDriver
{
    CameraModel family;
    CameraLinkState ls;
    bool eventPending;
    CameraLinkEvent event;
    CameraTelemetry queue[8];
    uint8_t qn;
    bool pending;
    CameraCommand pendingCmd;
    CameraCommand lastSent;
    RecordDecision lastDecision;
    CameraMode lastMode;
    uint32_t sent;
    bool outcomePending;
    CameraCommandOutcome outcome;
    bool refuseModes;
    uint8_t heldSlot;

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
    bool sendRecord(RecordDecision d, uint32_t) override
    {
        if (pending || ls != CameraLinkState::Connected)
            return false;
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
    uint16_t modes;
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
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.stillDelivered();
    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Photo, r.truth.state(), "a still was shown as REC");
    TEST_ASSERT_EQUAL_STRING("FRNT PHO SHOT", r.elements().status);
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(), "a finished still was read as the camera stopping");

    TEST_ASSERT_EQUAL_STRING("FRNT PHO SHOT", r.elements().status);
    r.now += CameraTruth::kCaptureLatchMs;
    r.pump();
    TEST_ASSERT_EQUAL_STRING("FRNT PHO READY", r.elements().status);

    Rig b;
    b.fresh(CameraMode::Other, false);
    b.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL(CameraTruthState::Rec, b.truth.state());

    b.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE_MESSAGE(b.truth.recStop(),
                              "a capture finishing in OTH was read as the camera stopping");
    TEST_ASSERT_EQUAL_STRING("FRNT OTH", b.elements().status);
}

static void a_camera_that_has_not_reported_a_mode_claims_none()
{
    Rig r;
    r.report(CameraTelemetry::Field::BatteryPercent, 72);
    r.report(CameraTelemetry::Field::RemainingVideoSeconds, 42 * 60);
    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Ready, r.truth.state(),
                              "a camera with no mode reported is Ready");

    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Other, r.view().mode, "an unreported mode claimed Video");
    TEST_ASSERT_EQUAL_STRING("FRNT OTH", r.elements().status);

    TEST_ASSERT_FALSE_MESSAGE(r.view().capacity.valid,
                              "a capacity was shown for an unreported mode");
    TEST_ASSERT_EQUAL_STRING("BAT 72%", r.elements().media);

    TEST_ASSERT_EQUAL_MESSAGE(RecordDecision::None, recordDecision(r.truth, false),
                              "Record acted in a mode the bridge had not been told");

    r.report(CameraTelemetry::Field::Recording, 1);
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(),
                              "a recording ending in an unreported mode read as the camera stopping");
}

static void the_capture_token_is_anchored_on_the_ack_and_not_on_the_press()
{
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.stillDelivered(CameraCommandOutcome::Refused);
    TEST_ASSERT_FALSE(r.truth.capturing());
    TEST_ASSERT_EQUAL_STRING("FRNT PHO READY", r.elements().status);
}

static void a_second_delivered_press_restarts_the_capture_window()
{
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.stillDelivered();

    r.now += 1000;
    r.pump();
    TEST_ASSERT_TRUE(r.truth.capturing());
    r.stillDelivered();

    r.now += 1000;
    r.pump();
    TEST_ASSERT_TRUE_MESSAGE(r.truth.capturing(), "the second press did not restart the window");
    r.now += CameraTruth::kCaptureLatchMs;
    r.pump();
    TEST_ASSERT_FALSE(r.truth.capturing());
}

static void losing_the_camera_clears_the_capture_and_it_does_not_come_back()
{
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

        r.now += 100;
        r.truth.observeLink(1, CameraLinkState::Connected, r.now);
        r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
        TEST_ASSERT_FALSE_MESSAGE(r.truth.capturing(), "a returning camera took the token back");
        TEST_ASSERT_EQUAL_STRING("FRNT PHO READY", r.elements().status);
    }
}

static void the_capture_token_outranks_a_warning_for_its_window()
{
    Rig r;
    r.fresh(CameraMode::Photo, false);
    r.report(CameraTelemetry::Field::Storage, (uint32_t)CameraStorage::Full);
    TEST_ASSERT_EQUAL_STRING("FRNT CARD FULL", r.elements().status);

    r.stillDelivered();
    TEST_ASSERT_EQUAL_STRING("FRNT PHO SHOT", r.elements().status);

    r.now += CameraTruth::kCaptureLatchMs;
    r.pump();
    TEST_ASSERT_EQUAL_STRING("FRNT CARD FULL", r.elements().status);
}

static void the_token_follows_the_decision_not_the_mode_at_acknowledgement()
{
    Rig p;
    p.fresh(CameraMode::Photo, false);
    TEST_ASSERT_EQUAL(RecordDecision::Still, p.actions.record(p.now));
    p.drv.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    p.drv.ack();
    p.pump();
    TEST_ASSERT_TRUE_MESSAGE(p.truth.capturing(),
                             "a mode moving before the ack lost an acknowledged capture");

    Rig v;
    v.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::Start, v.actions.record(v.now));
    v.drv.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    v.drv.ack();
    v.pump();
    TEST_ASSERT_FALSE_MESSAGE(v.truth.capturing(),
                              "a video start acknowledged in Photo armed the capture latch");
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

    r.now += CameraTruth::kStaleMs;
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

static void a_camera_that_stops_by_itself_raises_rec_stop()
{
    Rig r;
    r.fresh(CameraMode::Video, true);
    r.report(CameraTelemetry::Field::Recording, 0);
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
    r.pump();
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(), "the bridge's own stop was reported as the camera's");
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", r.elements().status);
}

static void a_still_recording_report_between_the_stop_and_the_camera_keeps_the_anchor()
{
    Rig r;
    r.fresh(CameraMode::Video, true);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.record(r.now));
    r.drv.ack();
    r.pump();
    r.report(CameraTelemetry::Field::Recording, 1);
    r.report(CameraTelemetry::Field::Recording, 1);
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(), "a repeated 'still recording' cleared the anchor");
    TEST_ASSERT_EQUAL_STRING("FRNT VID READY", r.elements().status);
}

static void a_recording_the_camera_starts_again_supersedes_the_old_stop()
{
    Rig r;
    r.fresh(CameraMode::Video, true);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.record(r.now));
    r.drv.ack();
    r.pump();
    r.report(CameraTelemetry::Field::Recording, 0);
    r.report(CameraTelemetry::Field::Recording, 1);
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_TRUE(r.truth.recStop());
}

static void a_camera_that_vanished_while_recording_is_offline_never_rec_stop()
{
    Rig r;
    r.fresh(CameraMode::Video, true);
    r.truth.observeLink(1, CameraLinkState::Idle, r.now);
    TEST_ASSERT_FALSE(r.truth.recStop());
    TEST_ASSERT_EQUAL(CameraTruthState::CamLost, r.truth.state());
    const OsdElements e = r.elements();
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", e.status);

    Rig s;
    s.fresh(CameraMode::Video, true);
    s.now += CameraTruth::kLostMs + 1;
    s.pump();
    TEST_ASSERT_FALSE(s.truth.recStop());
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", s.elements().status);
}

static void an_unacknowledged_stop_does_not_anchor()
{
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
    Rig r;
    r.fresh(CameraMode::Video, true);
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_TRUE(r.truth.recStop());

    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    r.drv.ack(CameraCommandOutcome::Failed);
    r.pump();
    TEST_ASSERT_TRUE_MESSAGE(r.truth.recStop(), "a lost Mode command cleared REC STOP");

    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    r.drv.ack();
    r.pump();
    TEST_ASSERT_FALSE_MESSAGE(r.truth.recStop(), "a delivered Mode command left REC STOP up");
}

static void connecting_stale_lost_and_no_camera_all_read_offline_with_media_blank()
{
    Rig r;
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", r.elements().status);
    TEST_ASSERT_EQUAL_STRING("", r.elements().media);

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

    r.now += CameraTruth::kLostMs;
    r.pump();
    TEST_ASSERT_EQUAL(CameraTruthState::CamLost, r.truth.state());
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", r.elements().status);
    TEST_ASSERT_EQUAL_STRING("", r.elements().media);

    OsdView v;
    CameraTruth none;
    none.observeLink(0, CameraLinkState::Idle, 0);
    cameraOsdView(none, nullptr, v);
    OsdElements e;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("OFFLINE", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
}

static void a_low_level_is_shown_and_the_bridge_raises_no_warning_of_its_own()
{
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

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_EQUAL_STRING("FRNT OTH", r.elements().status);
    TEST_ASSERT_EQUAL_STRING("", r.elements().media);

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Burst);
    TEST_ASSERT_EQUAL_STRING("FRNT BST READY", r.elements().status);
    TEST_ASSERT_EQUAL_STRING("130PH", r.elements().media);
}

static void record_starts_or_stops_by_the_cameras_word_not_the_switch()
{
    Rig r;
    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::Start, r.actions.record(r.now));
    TEST_ASSERT_EQUAL(RecordDecision::Start, r.drv.lastDecision);
    r.drv.ack();
    r.pump();

    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.actions.record(r.now));
    TEST_ASSERT_EQUAL(RecordDecision::Stop, r.drv.lastDecision);
    r.drv.ack();
    r.pump();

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

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    const uint32_t before = r.actions.pressesLost();
    TEST_ASSERT_EQUAL(RecordDecision::None, r.actions.record(r.now));
    TEST_ASSERT_EQUAL_MESSAGE(before + 1, r.actions.pressesLost(),
                              "a press lost in OTH was not counted");
}

static void record_in_burst_is_one_shutter_press_and_shows_bst_shot()
{
    Rig r;
    r.fresh(CameraMode::Burst, false);
    TEST_ASSERT_EQUAL(RecordDecision::Still, r.actions.record(r.now));
    TEST_ASSERT_EQUAL(RecordDecision::Still, r.drv.lastDecision);
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sent);
    r.drv.ack();
    r.pump();
    TEST_ASSERT_EQUAL_STRING("FRNT BST SHOT", r.elements().status);

    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL(CameraTruthState::Photo, r.truth.state());

    r.now += CameraTruth::kCaptureLatchMs;
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_EQUAL_STRING("FRNT BST READY", r.elements().status);

    bool lost = true;
    TEST_ASSERT_EQUAL(RecordDecision::Still, recordEdgeDecision(r.truth, true, false, lost));
    TEST_ASSERT_FALSE(lost);
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_FALSE_MESSAGE(lost, "leaving a Burst switch counted a lost press");
}

static void the_driver_is_told_which_press_it_is_not_just_on_or_off()
{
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

    r.now += CameraTruth::kStaleMs + 1;
    r.pump();
    TEST_ASSERT_EQUAL(RecordDecision::None, r.actions.record(r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sent);
    TEST_ASSERT_EQUAL_UINT32(2, r.actions.pressesLost());
}

static void change_mode_follows_the_five_case_table()
{
    Rig r;
    r.fresh(CameraMode::Video, false);
    CameraMode t;
    const uint16_t V = cameraModeBit(CameraMode::Video), P = cameraModeBit(CameraMode::Photo),
                   O = cameraModeBit(CameraMode::Other);

    TEST_ASSERT_FALSE(changeModeDecision(r.truth, 0, false, t));
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, P, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | P | O, false, t));
    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Video, t, "a press targeted OTH");
    TEST_ASSERT_FALSE_MESSAGE(changeModeDecision(r.truth, O, false, t),
                              "Other alone was treated as an enabled mode");
    TEST_ASSERT_FALSE(changeModeDecision(r.truth, V | P, true, t));
}

static void change_mode_cycles_video_photo_burst_over_the_enabled_modes()
{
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

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Burst, t);
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Burst);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, V | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, P | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Burst, t);

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Video);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, P | B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);
    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Burst, t);

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Burst);
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, B, false, t));
    TEST_ASSERT_EQUAL(CameraMode::Burst, t);
}

static void a_record_switch_edge_never_reads_recording_state()
{
    Rig r;
    bool lost = false;

    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::Start, recordEdgeDecision(r.truth, true, false, lost));
    TEST_ASSERT_FALSE(lost);
    TEST_ASSERT_EQUAL(RecordDecision::Stop, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_FALSE(lost);

    r.report(CameraTelemetry::Field::Recording, 1);
    TEST_ASSERT_EQUAL_MESSAGE(RecordDecision::Start,
                              recordEdgeDecision(r.truth, true, false, lost),
                              "a Switch's Enter was resolved against recording state");
    TEST_ASSERT_EQUAL(RecordDecision::Stop, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_EQUAL(RecordDecision::Stop, recordDecision(r.truth, false));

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

    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_FALSE_MESSAGE(lost, "Photo's Leave was counted as a lost command");
}

static void a_record_switch_edge_is_lost_in_other_and_while_unavailable()
{
    Rig r;
    bool lost = false;

    r.fresh(CameraMode::Other, false);
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, true, false, lost));
    TEST_ASSERT_TRUE(lost);
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, false, false, lost));
    TEST_ASSERT_TRUE(lost);

    r.fresh(CameraMode::Video, false);
    TEST_ASSERT_EQUAL(RecordDecision::None, recordEdgeDecision(r.truth, true, true, lost));
    TEST_ASSERT_TRUE(lost);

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

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Photo);
    TEST_ASSERT_EQUAL(RecordDecision::None, r.actions.recordEdge(false, r.now));
    TEST_ASSERT_EQUAL_UINT32(2, r.drv.sent);
    TEST_ASSERT_EQUAL_UINT32(0, r.actions.pressesLost());

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_EQUAL(RecordDecision::None, r.actions.recordEdge(true, r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());
}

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

static void a_selector_region_is_explicit_and_never_suppressed()
{
    CameraMode t;
    bool lost;
    const uint16_t V = cameraModeBit(CameraMode::Video), P = cameraModeBit(CameraMode::Photo),
                   O = cameraModeBit(CameraMode::Other), all = kCameraCanonicalModeMask;
    const CameraProfile every(all, all, true), videoOnly(V, V, true);

    TEST_ASSERT_TRUE(selectorModeDecision(V | P, every, CameraMode::Video, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(selectorModeDecision(V | P, every, CameraMode::Photo, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);

    TEST_ASSERT_TRUE(selectorModeDecision(V, every, CameraMode::Photo, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(selectorModeDecision(V, every, CameraMode::Video, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(selectorModeDecision(P, every, CameraMode::Video, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Photo, t);

    TEST_ASSERT_FALSE(selectorModeDecision(0, every, CameraMode::Video, t, lost));
    TEST_ASSERT_TRUE(lost);
    TEST_ASSERT_FALSE(selectorModeDecision(O, every, CameraMode::Video, t, lost));
    TEST_ASSERT_TRUE(lost);
    TEST_ASSERT_FALSE(selectorModeDecision(V | P, every, CameraMode::Other, t, lost));
    TEST_ASSERT_TRUE(lost);
    TEST_ASSERT_FALSE(selectorModeDecision(V | P, CameraProfile(), CameraMode::Video, t, lost));
    TEST_ASSERT_TRUE(lost);

    TEST_ASSERT_TRUE(selectorModeDecision(V | P, videoOnly, CameraMode::Video, t, lost));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_FALSE(selectorModeDecision(V | P, videoOnly, CameraMode::Photo, t, lost));
    TEST_ASSERT_FALSE(lost);
    TEST_ASSERT_FALSE(selectorModeDecision(P, videoOnly, CameraMode::Video, t, lost));
    TEST_ASSERT_FALSE(lost);
    TEST_ASSERT_FALSE(selectorModeDecision(P, videoOnly, CameraMode::Photo, t, lost));
    TEST_ASSERT_FALSE(lost);
}

static void a_selector_sends_the_region_the_camera_is_already_in()
{
    Rig r;
    r.fresh(CameraMode::Video, false);

    CameraMode t;
    TEST_ASSERT_TRUE(changeModeDecision(r.truth, cameraModeBit(CameraMode::Video), false, t));
    TEST_ASSERT_EQUAL(CameraMode::Video, t);
    TEST_ASSERT_TRUE(r.actions.setMode(&r.rec, r.modes, CameraMode::Video, r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.drv.sent);
}

static void a_selector_needs_no_confirmed_mode_but_still_needs_the_camera()
{
    Rig r;
    CameraMode t;
    r.report(CameraTelemetry::Field::Recording, 0);
    TEST_ASSERT_FALSE(r.truth.mode().valid);
    TEST_ASSERT_TRUE(r.truth.commandable());

    TEST_ASSERT_FALSE(changeModeDecision(r.truth, r.modes, false, t));
    TEST_ASSERT_TRUE(r.actions.setMode(&r.rec, r.modes, CameraMode::Photo, r.now));

    TEST_ASSERT_FALSE(r.actions.setMode(&r.rec, r.modes, CameraMode::Video, r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());

    r.drv.ack(CameraCommandOutcome::Acked);
    r.pump();
    TEST_ASSERT_FALSE(r.actions.setMode(nullptr, r.modes, CameraMode::Video, r.now));
    TEST_ASSERT_EQUAL_UINT32(2, r.actions.pressesLost());
}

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

    r.drv.refuseModes = true;
    TEST_ASSERT_FALSE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());
}

static void an_enabled_mode_this_release_cannot_drive_is_never_targeted()
{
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

    r.report(CameraTelemetry::Field::Mode, (uint32_t)CameraMode::Other);
    TEST_ASSERT_TRUE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL(CameraMode::Video, r.drv.lastMode);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.actions.pressesLost(), "a press was lost to the filter");
}

static void an_expected_model_is_driven_only_to_the_modes_a_run_has_driven()
{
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

    r.modes = cameraModeBit(CameraMode::Other);
    const uint32_t sentBefore = r.drv.sent;
    TEST_ASSERT_FALSE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(sentBefore, r.drv.sent, "a command was sent for an undriven mode");
    TEST_ASSERT_EQUAL_UINT32(1, r.actions.pressesLost());

    r.rec.model = CameraModel::Unknown;
    r.modes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo));
    TEST_ASSERT_FALSE(r.actions.changeMode(&r.rec, r.modes, r.now));
    TEST_ASSERT_EQUAL_UINT32(sentBefore, r.drv.sent);
}

static void a_profile_never_claims_to_drive_a_mode_the_camera_does_not_offer()
{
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
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, cameraModesLacked(kModels[i]),
                                         "a listed model lacks a mode, or an unconfirmed one lacks any");
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, (uint16_t)(p.supportedModes & cameraModeBit(CameraMode::Other)),
                                         "a profile claimed OTH as a supported mode");
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, (uint16_t)(p.drivableModes & cameraModeBit(CameraMode::Other)),
                                         "a profile claimed OTH as a drivable mode");
    }
    const CameraProfile &g = cameraProfileFor(CameraModel::GoPro);
    TEST_ASSERT_TRUE(g.confirmed);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(kCameraCanonicalModeMask, g.supportedModes,
                                     "the GoPro offers the three canonical modes");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(kCameraCanonicalModeMask, g.drivableModes,
                                     "the GoPro drives the three canonical modes");

    const CameraProfile &n = cameraProfileFor(CameraModel::OsmoNano);
    TEST_ASSERT_TRUE(n.confirmed);
    TEST_ASSERT_EQUAL_UINT16(kCameraCanonicalModeMask, n.supportedModes);
    TEST_ASSERT_EQUAL_UINT16(kCameraCanonicalModeMask, n.drivableModes);
}

static void no_model_is_verified_and_an_unknown_one_is_unsupported()
{
    TEST_ASSERT_TRUE(cameraSupportFor(CameraModel::GoPro) == CameraSupport::Expected);
    TEST_ASSERT_TRUE(cameraSupportFor(CameraModel::OsmoNano) == CameraSupport::Expected);
    TEST_ASSERT_TRUE(cameraSupportFor(CameraModel::Unknown) == CameraSupport::Unsupported);
}

void a_value_carries_the_source_that_reported_it()
{
    Rig r;
    r.report(CameraTelemetry::Field::RemainingPhotos, 3028, 2);
    TEST_ASSERT_TRUE(r.truth.remainingPhotos().valid);
    TEST_ASSERT_EQUAL_UINT32(3028, r.truth.remainingPhotos().value);
    TEST_ASSERT_EQUAL_UINT8(2, r.truth.remainingPhotos().source);

    r.report(CameraTelemetry::Field::BatteryPercent, 97);
    TEST_ASSERT_EQUAL_UINT8(0, r.truth.batteryPercent().source);
}

void a_later_value_from_another_source_takes_the_provenance_with_it()
{
    Rig r;
    r.report(CameraTelemetry::Field::RemainingPhotos, 3028, 2);
    r.report(CameraTelemetry::Field::RemainingPhotos, 0, 1);
    TEST_ASSERT_EQUAL_UINT32(0, r.truth.remainingPhotos().value);
    TEST_ASSERT_EQUAL_UINT8(1, r.truth.remainingPhotos().source);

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
        cameraUpdate(active, actions, truth, now, false);
    };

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

    now += CameraTruth::kStaleMs + 1;
    pass();
    TEST_ASSERT_EQUAL(CameraTruthState::CamStale, truth.state());

    now += CameraTruth::kLostMs;
    pass();
    TEST_ASSERT_EQUAL(CameraTruthState::CamLost, truth.state());
}

namespace
{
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
        nano.ls = CameraLinkState::Idle;
    }

    void pass(bool binding)
    {
        hearAll(scan, set, now);
        cameraUpdate(active, actions, truth, now, binding);
    }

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

    void addCamera2()
    {
        const uint8_t other[kCameraBondBytes] = {9, 8, 7, 6, 5, 4, 1};
        TEST_ASSERT_EQUAL_UINT8(2, set.add(CameraModel::OsmoNano, other, sizeof other, "Camera 2", "CAM2"));
    }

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

    void bindCamera2(uint32_t ms)
    {
        releaseForBind();

        now += ms;
        pass(true);

        nano.ls = CameraLinkState::Connected;
        active.adopt(2);
        pass(true);
        pass(false);
        TEST_ASSERT_EQUAL_UINT8(2, active.activeSlot());
    }
};

} // namespace

static void a_released_camera_reads_as_not_held_while_the_bind_runs()
{
    BindRig r;
    r.aCameraReporting();
    r.releaseForBind();

    TEST_ASSERT_EQUAL(CameraTruthState::CamLost, r.truth.state());
    TEST_ASSERT_EQUAL_UINT8(1, r.active.activeSlot());
}

static void a_newly_bound_camera_that_has_said_nothing_is_connecting_not_lost()
{
    BindRig r;
    r.aCameraReporting();
    r.bindCamera2(CameraTruth::kLostMs + 1);

    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Connecting, r.truth.state(),
                              "the released camera's reports were carried onto the bound one");
    TEST_ASSERT_FALSE(r.truth.batteryPercent().valid);
}

static void a_newly_bound_camera_does_not_wear_the_released_cameras_reports()
{
    BindRig r;
    r.aCameraReporting();
    r.bindCamera2(1000);

    TEST_ASSERT_EQUAL_MESSAGE(CameraTruthState::Connecting, r.truth.state(),
                              "camera 2 was shown in camera 1's mode");
    TEST_ASSERT_FALSE_MESSAGE(r.truth.batteryPercent().valid,
                              "camera 2 was shown camera 1's battery");
    TEST_ASSERT_FALSE(r.truth.mode().valid);
}

static void a_camera_change_with_no_link_edge_still_resets_the_truth()
{
    BindRig r;
    r.aCameraReporting();
    TEST_ASSERT_TRUE(r.truth.batteryPercent().valid);

    r.addCamera2();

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

static void a_switch_is_seen_by_the_truth_before_the_next_pass()
{
    BindRig r;
    r.aCameraReporting();
    r.addCamera2();
    r.pass(false);

    r.active.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(2, r.active.activeSlot());
    TEST_ASSERT_EQUAL(CameraTruthState::Video, r.truth.state());

    cameraObserveActive(r.active, r.truth, r.now);
    TEST_ASSERT_FALSE_MESSAGE(cameraFactsValid(r.truth.state()), "camera 2 was shown camera 1's state");
    TEST_ASSERT_FALSE(r.truth.batteryPercent().valid);
    OsdView v;
    cameraOsdView(r.truth, r.set.bySlot(r.active.activeSlot()), v);
    TEST_ASSERT_TRUE(v.offline);
}

static void removing_the_active_camera_is_seen_by_the_truth_at_once()
{
    BindRig r;
    r.aCameraReporting();

    r.active.clearActive();
    TEST_ASSERT_EQUAL(CameraTruthState::Video, r.truth.state());
    cameraObserveActive(r.active, r.truth, r.now);
    TEST_ASSERT_EQUAL(CameraTruthState::CamOff, r.truth.state());
    TEST_ASSERT_FALSE(r.truth.batteryPercent().valid);
}

static void a_binds_release_is_seen_by_the_truth_at_once()
{
    BindRig r;
    r.aCameraReporting();

    r.release();
    TEST_ASSERT_EQUAL(CameraTruthState::Video, r.truth.state());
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
