// Lazy camera start (a camera woken by Record alone, a status scan keeping the
// detected set's state current) on the screens: the OSD's STBY and WAKE (rank,
// element 2 blank, the fifteen-character bound), the Cameras tab's live rows
// under the status scan and today's rows without it, the Status JSON's two
// states, and standby raising no Diagnostics condition.

#include <string.h>

#include <unity.h>

#include "CameraBond.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "DiagDerive.h"
#include "NullDriver.h"
#include "OsdCompose.h"
#include "OsdFormatter.h"
#include "SnapshotJson.h"

void setUp() {}
void tearDown() {}

namespace
{

OsdView camera(const char *name)
{
    OsdView v;
    strcpy(v.name, name);
    v.batteryValid = true;
    v.batteryPercent = 80;
    return v;
}

struct StubDriver : NullDriver
{
    CameraProtocol protocol() const override { return CameraProtocol::OpenGoPro; }
    CameraReadiness advertReadiness(const AdvertFacts &) const override { return heard; }
    CameraReadiness heard = CameraReadiness::Unknown;
};

struct SetRig
{
    StubDriver drv;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    uint32_t now = 1000;

    SetRig()
        : scan(drivers), set(scan, 30000)
    {
        drivers.add(drv);
        CameraRecord r;
        r.slot = 1;
        r.model = CameraModel::GoPro;
        BleBond b;
        b.addr[0] = 0x10;
        b.type = 1;
        r.bondLen = b.pack(r.bond);
        set.restore(r);
    }

    void hear(CameraReadiness rd)
    {
        BleAdvert a = {};
        TEST_ASSERT_TRUE(BleBond::unpack(*set.bySlot(1), a.bond));
        a.ms = now;
        drv.heard = rd;
        scan.hear(a);
    }

    void pass(uint32_t ms)
    {
        now += ms;
        scan.update(now);
        set.observe(now);
    }

    CameraPresence row() const { return set.presence(*set.bySlot(1)); }
};

} // namespace

void standby_reads_stby_with_element_two_blank()
{
    OsdView v = camera("FRNT");
    v.offline = true; // the truth's collapse beneath it
    v.lazy = CameraLazy::Standby;
    OsdElements e;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT STBY", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
}

void a_wake_reads_wake_with_element_two_blank()
{
    OsdView v = camera("FRNT");
    v.offline = true;
    v.lazy = CameraLazy::Waking;
    OsdElements e;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT WAKE", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
}

void neither_flag_leaves_offline_as_it_was()
{
    OsdView v = camera("FRNT");
    v.offline = true;
    OsdElements e;
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", e.status);
    TEST_ASSERT_EQUAL_STRING("", e.media);
    TEST_ASSERT_TRUE(OsdView().lazy == CameraLazy::None);
    v.lazy = CameraLazy::Unheard; // the truth's own OFFLINE
    osdFormat(v, e);
    TEST_ASSERT_EQUAL_STRING("FRNT OFFLINE", e.status);
}

void both_words_fit_the_element_with_the_longest_name()
{
    OsdView v = camera("WWWW");
    OsdElements e;
    v.lazy = CameraLazy::Standby;
    osdFormat(v, e);
    TEST_ASSERT_TRUE(strlen(e.status) <= kOsdElementChars);
    v.lazy = CameraLazy::Waking;
    osdFormat(v, e);
    TEST_ASSERT_TRUE(strlen(e.status) <= kOsdElementChars);
}

void setup_shows_the_words_the_flight_would()
{
    OsdComposeInputs in;
    in.mode = OsdViewMode::Setup;
    in.camera = camera("FRNT");
    in.camera.lazy = CameraLazy::Standby;
    OsdElements e;
    osdCompose(in, e);
    TEST_ASSERT_EQUAL_STRING("FRNT STBY", e.status);
    in.camera.lazy = CameraLazy::Waking;
    osdCompose(in, e);
    TEST_ASSERT_EQUAL_STRING("FRNT WAKE", e.status);
}

void without_the_status_scan_a_row_is_todays()
{
    SetRig r;
    r.pass(10);
    r.hear(CameraReadiness::Awake);
    r.pass(10);
    TEST_ASSERT_TRUE(r.row() == CameraPresence::DetectedAwake);
    r.pass(60000); // long after the window: still the window's reading
    TEST_ASSERT_TRUE(r.row() == CameraPresence::DetectedAwake);
    r.hear(CameraReadiness::Unknown);
    TEST_ASSERT_TRUE(r.row() == CameraPresence::Detected); // the last advertisement, as before
}

void under_the_status_scan_a_row_is_live()
{
    SetRig r;
    r.pass(10);
    r.hear(CameraReadiness::Awake);
    r.pass(31000); // the window closes over it
    r.scan.setStatusScan(true);
    r.hear(CameraReadiness::Asleep);
    r.pass(10);
    TEST_ASSERT_TRUE(r.row() == CameraPresence::DetectedAsleep);
    r.hear(CameraReadiness::Unknown); // a scan response with no state
    TEST_ASSERT_TRUE(r.row() == CameraPresence::DetectedAsleep);
    r.pass(kLazyUnheardMs);
    TEST_ASSERT_TRUE(r.row() == CameraPresence::DetectedOffline);
    r.hear(CameraReadiness::Awake);
    r.pass(10);
    TEST_ASSERT_TRUE(r.row() == CameraPresence::DetectedAwake);
    TEST_ASSERT_EQUAL_STRING("DetectedOffline", cameraPresenceName(CameraPresence::DetectedOffline));
}

void a_camera_first_heard_after_the_window_stays_not_detected()
{
    SetRig r;
    r.pass(10);    // the window opens
    r.pass(31000); // and closes over nothing
    r.scan.setStatusScan(true);
    r.hear(CameraReadiness::Awake);
    r.pass(10);
    TEST_ASSERT_TRUE(r.row() == CameraPresence::NotDetected);
}

void the_status_json_carries_the_active_cameras_lazy_state()
{
    SetupSnapshot s;
    s.haveActive = true;
    s.active.slot = 1;
    static char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"activeLazy\":null"));
    s.activeLazy = CameraLazy::Standby;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"activeLazy\":\"Standby\""));
    s.activeLazy = CameraLazy::Waking;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"activeLazy\":\"Waking\""));
    s.activeLazy = CameraLazy::Unheard; // the active object's offline says it
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"activeLazy\":null"));
}

void the_osd_view_carries_the_state_beside_the_collapse()
{
    CameraTruth truth; // nothing reported: collapsed to OFFLINE
    OsdView v;
    cameraOsdView(truth, nullptr, v, CameraLazy::Standby);
    TEST_ASSERT_TRUE(v.offline);
    TEST_ASSERT_TRUE(v.lazy == CameraLazy::Standby);
    cameraOsdView(truth, nullptr, v);
    TEST_ASSERT_TRUE(v.lazy == CameraLazy::None);
}

void standby_raises_no_offline_condition_and_a_wake_does()
{
    DiagInputs in;
    in.cameraStack = true;
    in.pairedCameras = 1;
    in.anyCameraDetected = true;
    in.activeOffline = true;
    in.activeStandby = true;
    DiagDerive dd;
    Diagnostics d;
    dd.derive(in, d);
    TEST_ASSERT_NULL(d.find(Condition::ActiveCameraOffline));
    in.activeStandby = false; // a wake, or no lazy start
    dd.derive(in, d);
    TEST_ASSERT_NOT_NULL(d.find(Condition::ActiveCameraOffline));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(standby_reads_stby_with_element_two_blank);
    RUN_TEST(a_wake_reads_wake_with_element_two_blank);
    RUN_TEST(neither_flag_leaves_offline_as_it_was);
    RUN_TEST(both_words_fit_the_element_with_the_longest_name);
    RUN_TEST(setup_shows_the_words_the_flight_would);
    RUN_TEST(without_the_status_scan_a_row_is_todays);
    RUN_TEST(under_the_status_scan_a_row_is_live);
    RUN_TEST(a_camera_first_heard_after_the_window_stays_not_detected);
    RUN_TEST(the_status_json_carries_the_active_cameras_lazy_state);
    RUN_TEST(the_osd_view_carries_the_state_beside_the_collapse);
    RUN_TEST(standby_raises_no_offline_condition_and_a_wake_does);
    return UNITY_END();
}
