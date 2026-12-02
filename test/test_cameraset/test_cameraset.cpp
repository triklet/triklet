// The set, the detected set and its window, selection and connection
// ownership, and Switch Camera, driven over a scripted driver with an injected
// clock; plus the reconnect backoff and the seen table the central feeds
// detection from. These are the native halves of the camera set, the detected
// set, the active camera and Switch Camera cases, and of a scan hearing another
// camera while one is connected, Switch Camera with no other camera detected,
// and the active camera removed in Setup; the bench halves (a real GoPro, a BLE
// trace) stay OPEN with their owners.

#include <string.h>

#include <unity.h>

#include "ActiveCamera.h"
#include "Backoff.h"
#include "BleClients.h"
#include "BleDial.h"
#include "CameraBond.h"
#include "CameraProfile.h"
#include "CameraScan.h"
#include "CameraSet.h"

void setUp() {}
void tearDown() {}

namespace
{

// A driver whose transport the test scripts: `present[slot]` decides whether a
// directed connect to that slot completes, one update resolves a pending
// connect into an event, and advertise() is the scan the rig hands over
// hearing a slot's address, with the readiness this driver reads off it. It
// never scans -- every connection is directed.
struct FakeDriver : public CameraDriver
{
    // The family this one serves. A GoPro unless a test says otherwise, which
    // is what the two-driver cases below vary.
    CameraModel family;
    CameraLinkState ls;
    uint8_t attempt; // the slot connect() last named
    uint8_t held;    // the slot connected, while Connected
    bool present[kCameraSlots + 1];
    uint32_t connects;
    uint32_t disconnects;
    uint32_t refusedByFamily;

    bool pending;
    CameraLinkEvent event;

    CameraScan *scan;
    const CameraSet *set;
    CameraReadiness heard; // what the advertisement being heard says

    FakeDriver()
        : family(CameraModel::GoPro), ls(CameraLinkState::Idle), attempt(0), held(0), present(), connects(0), disconnects(0),
          refusedByFamily(0),
          pending(false), event(CameraLinkEvent::Failed), scan(nullptr), set(nullptr),
          heard(CameraReadiness::Unknown) {}

    CameraProtocol protocol() const override { return cameraModelFacts(family).protocol; }
    void connect(const CameraRecord &r, uint32_t, bool) override
    {
        attempt = r.slot;
        // As the real driver does: a driver connects to the family it serves
        // and refuses any other record, however available it is.
        if (r.model != family)
        {
            refusedByFamily++;
            ls = CameraLinkState::Idle;
            pending = true;
            event = CameraLinkEvent::Failed;
            return;
        }
        ls = CameraLinkState::Connecting;
        connects++;
    }
    void disconnect() override
    {
        ls = CameraLinkState::Idle;
        held = 0;
        disconnects++;
    }
    CameraLinkState linkState() const override { return ls; }
    bool takeLinkEvent(CameraLinkEvent &out) override
    {
        if (!pending)
            return false;
        out = event;
        pending = false;
        return true;
    }
    void update(uint32_t) override
    {
        if (ls == CameraLinkState::Connecting)
        {
            const bool ok = present[attempt];
            ls = ok ? CameraLinkState::Connected : CameraLinkState::Idle;
            held = ok ? attempt : 0;
            pending = true;
            event = ok ? CameraLinkEvent::Connected : CameraLinkEvent::Failed;
        }
    }
    void loseConnection()
    {
        ls = CameraLinkState::Idle;
        held = 0;
        pending = true;
        event = CameraLinkEvent::Lost;
    }

    // Phase 5's surface, unused by the connection tests: no telemetry, and a
    // command while connected is accepted and never answered.
    bool takeTelemetry(CameraTelemetry &) override { return false; }
    bool sendRecord(RecordDecision, uint32_t) override { return ls == CameraLinkState::Connected; }
    bool sendMode(CameraMode, uint32_t) override { return ls == CameraLinkState::Connected; }
    bool commandPending() const override { return false; }
    bool takeCommandOutcome(CameraCommand &, CameraCommandOutcome &) override { return false; }

    void advertise(uint8_t slot, uint32_t now, CameraReadiness r = CameraReadiness::Unknown)
    {
        BleAdvert a = {};
        TEST_ASSERT_TRUE(BleBond::unpack(*set->bySlot(slot), a.bond));
        a.ms = now;
        heard = r;
        scan->hear(a);
        heard = CameraReadiness::Unknown;
    }
    CameraReadiness advertReadiness(const AdvertFacts &) const override { return heard; }
    bool holds(const CameraRecord &r) const override
    {
        return ls == CameraLinkState::Connected && held == r.slot;
    }
};

const uint32_t kW = 30000;     // the detected set's detection window
const uint32_t kTBoot = 10000; // ActiveCamera's default listening period

// A bond and a paired record with a one-byte-distinct address, shared by the
// rig and by the table tests below the set, so one place decides what a test
// address looks like.
BleBond bondAt(uint8_t addrByte)
{
    BleBond b;
    b.addr[0] = addrByte;
    for (uint8_t i = 1; i < 6; i++)
        b.addr[i] = (uint8_t)(i + 1);
    b.type = 1; // static random, as both bench cameras advertise
    return b;
}

CameraRecord recordAt(uint8_t addrByte)
{
    CameraRecord r;
    r.slot = 1; // any non-zero: used() is the whole membership bit
    r.bondLen = bondAt(addrByte).pack(r.bond);
    return r;
}

// Restored into the set's lowest free slot, as the boot does.
uint8_t restoredAt(CameraSet &set, uint8_t addrByte, CameraModel m, const char *name, const char *osd)
{
    CameraRecord rec = recordAt(addrByte);
    rec.slot = set.freeSlot();
    rec.model = m;
    strcpy(rec.cameraName, name);
    strcpy(rec.osdName, osd);
    return set.restore(rec);
}

struct Rig
{
    FakeDriver drv;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    ActiveCamera ac;
    uint32_t now;

    Rig()
        : drv(), drivers(), scan(drivers), set(scan, kW), ac(set, drivers), now(0)
    {
        drivers.add(drv);
        drv.scan = &scan;
        drv.set = &set;
    }

    // The scan's filter as the set last published it.
    BondList watched() const { return scan.want().watched; }
    BleBond watchedAt(uint8_t i) const
    {
        BleBond b;
        TEST_ASSERT_TRUE(watched().at(i, b));
        return b;
    }

    // As the boot does (ConfigRuntime::restoreSet): a restored record is paired
    // and not yet detected. bind() is the Pair sheet's path, which detects at
    // once, so the rig does not use it to stock a set.
    uint8_t add(uint8_t addrByte, CameraModel m = CameraModel::GoPro)
    {
        return restoredAt(set, addrByte, m, "Front GoPro", "FRNT");
    }

    uint8_t bind(uint8_t addrByte)
    {
        uint8_t raw[kCameraBondBytes];
        const uint8_t n = bondAt(addrByte).pack(raw);
        return set.add(CameraModel::GoPro, raw, n, "New", "NEW");
    }

    // A camera the scan can hear and the transport can reach.
    void present(uint8_t slot, CameraReadiness rd = CameraReadiness::Unknown)
    {
        drv.present[slot] = true;
        drv.advertise(slot, now, rd);
    }

    // Entering RUN: the listening period runs out -- whether or not every camera
    // was heard -- and the selection it ends in is connected. The cameras that
    // advertised before it were heard inside the window.
    void start()
    {
        ac.begin();
        ac.update(now);
        now += kTBoot;
        pump();
    }

    // Runs one attempt to completion: the due update begins it, the next
    // resolves the Connecting state the driver moved to.
    void pump()
    {
        ac.update(now);
        now += 1;
        ac.update(now);
    }

    bool detectedAt(uint8_t priorityIndex) const
    {
        return set.detected(*set.byPriority(priorityIndex));
    }
};

// An image carrying BOTH drivers, GoPro and Osmo Nano. Detection is the scan's,
// because detection is the radio's and not a family's (it is an address match);
// what varies here is which driver a record's model chooses. Separate from Rig
// so the single-driver cases above keep testing what they were written to test
// -- that a model this image does not serve is never selected -- which holds
// only while the Nano is absent.
struct TwoModelRig
{
    FakeDriver gopro;
    FakeDriver nano;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    ActiveCamera ac;
    uint32_t now;

    TwoModelRig()
        : gopro(), nano(), drivers(), scan(drivers), set(scan, kW), ac(set, drivers), now(0)
    {
        nano.family = CameraModel::OsmoNano;
        drivers.add(gopro);
        drivers.add(nano);
        gopro.scan = &scan;
        gopro.set = &set;
    }

    uint8_t add(uint8_t addrByte, CameraModel m)
    {
        return restoredAt(set, addrByte, m, "Camera", "CAM1");
    }

    // Reachable by whichever driver serves it, and heard by the one radio.
    void present(uint8_t slot, CameraModel m)
    {
        (m == CameraModel::OsmoNano ? nano : gopro).present[slot] = true;
        gopro.advertise(slot, now);
    }

    void start()
    {
        ac.begin();
        ac.update(now);
        now += kTBoot;
        pump();
    }

    void pump()
    {
        ac.update(now);
        now += 1;
        ac.update(now);
    }
};

} // namespace

// ---- The camera set ---------------------------------------------------------

static void eight_cameras_fill_the_slots_then_a_ninth_is_set_full()
{
    Rig r;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        TEST_ASSERT_EQUAL_UINT8(i + 1, r.add((uint8_t)(0x10 + i)));
    }
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, r.set.count());
    TEST_ASSERT_TRUE(r.set.full());
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, r.add(0x99), "a ninth pairing was not SET_FULL");
}

static void removing_a_slot_frees_it_and_the_next_camera_takes_it()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.add(0x30);

    TEST_ASSERT_TRUE(r.set.removeSlot(2));
    TEST_ASSERT_NULL(r.set.bySlot(2));
    TEST_ASSERT_EQUAL_UINT8(2, r.set.count());

    // The lowest free slot, and the newcomer's own bond, not the old one.
    TEST_ASSERT_EQUAL_UINT8(2, r.add(0x40));
    uint8_t raw[kCameraBondBytes];
    const uint8_t n = bondAt(0x40).pack(raw);
    TEST_ASSERT_EQUAL_UINT8(n, r.set.bySlot(2)->bondLen);
    TEST_ASSERT_EQUAL_MEMORY(raw, r.set.bySlot(2)->bond, n);
}

// The boot's restore: a record goes back into the slot it was
// paired in, whatever is free below it, at the end of the order; its address
// reaches the scan's filter; a taken slot is refused; and add() still takes
// the lowest free slot afterwards.
static void a_restored_record_keeps_its_slot_and_reaches_the_filter()
{
    Rig r;
    CameraRecord c;
    c.slot = 3;
    c.model = CameraModel::GoPro;
    c.bondLen = bondAt(0x33).pack(c.bond);
    strcpy(c.cameraName, "GoPro 3");
    strcpy(c.osdName, "CAM3");

    TEST_ASSERT_EQUAL(3, r.set.restore(c));
    TEST_ASSERT_EQUAL(1, r.set.count());
    TEST_ASSERT_EQUAL(3, r.set.byPriority(0)->slot);
    TEST_ASSERT_EQUAL_STRING("GoPro 3", r.set.bySlot(3)->cameraName);
    TEST_ASSERT_EQUAL(1, r.watched().count());
    TEST_ASSERT_TRUE(r.watchedAt(0) == bondAt(0x33));

    TEST_ASSERT_EQUAL(0, r.set.restore(c));
    TEST_ASSERT_EQUAL(1, r.add(0x11));
    TEST_ASSERT_EQUAL(1, r.set.byPriority(1)->slot);
}

static void priority_is_reordered_and_holds_the_slots()
{
    Rig r;
    r.add(0x10); // slot 1
    r.add(0x20); // slot 2
    r.add(0x30); // slot 3
    // Default priority is pairing order: slots 1, 2, 3.
    TEST_ASSERT_EQUAL_UINT8(1, r.set.byPriority(0)->slot);
    TEST_ASSERT_EQUAL_UINT8(3, r.set.byPriority(2)->slot);

    r.set.raisePriority(2); // slot 3 moves above slot 2
    TEST_ASSERT_EQUAL_UINT8(1, r.set.byPriority(0)->slot);
    TEST_ASSERT_EQUAL_UINT8(3, r.set.byPriority(1)->slot);
    TEST_ASSERT_EQUAL_UINT8(2, r.set.byPriority(2)->slot);

    r.set.lowerPriority(0); // slot 1 drops below slot 3
    TEST_ASSERT_EQUAL_UINT8(3, r.set.byPriority(0)->slot);
    TEST_ASSERT_EQUAL_UINT8(1, r.set.byPriority(1)->slot);
}

// ---- Availability -----------------------------------------------------------

// A Save followed in memory: names on a held slot, and an order that is every
// held slot exactly once -- anything else changes nothing.
static void the_set_takes_new_names_and_a_whole_order()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.add(0x30);
    TEST_ASSERT_TRUE(r.set.rename(2, "Chest mount with a long name", "CHST"));
    TEST_ASSERT_EQUAL_STRING("Chest mount with a l", r.set.bySlot(2)->cameraName);
    TEST_ASSERT_EQUAL_STRING("CHST", r.set.bySlot(2)->osdName);
    TEST_ASSERT_FALSE(r.set.rename(5, "x", "X"));

    const uint8_t order[] = {3, 1, 2};
    TEST_ASSERT_TRUE(r.set.setOrder(order, 3));
    TEST_ASSERT_EQUAL_UINT8(3, r.set.byPriority(0)->slot);
    TEST_ASSERT_EQUAL_UINT8(2, r.set.byPriority(2)->slot);

    const uint8_t repeated[] = {1, 1, 2};
    const uint8_t missing[] = {1, 2};
    const uint8_t stranger[] = {1, 2, 4};
    TEST_ASSERT_FALSE(r.set.setOrder(repeated, 3));
    TEST_ASSERT_FALSE(r.set.setOrder(missing, 2));
    TEST_ASSERT_FALSE(r.set.setOrder(stranger, 3));
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(3, r.set.byPriority(0)->slot, "a refused order changed the set");
}

// The paired-camera list's presentation: connected first, then availability
// with what the advertisement said; unknown readiness is Available, never
// asleep.
static void presence_reads_connection_availability_and_readiness()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.add(0x30);
    r.add(0x40);
    r.present(1);
    r.present(2, CameraReadiness::Awake);
    r.present(3, CameraReadiness::Asleep);
    r.start(); // slot 1, highest priority and not asleep, is connected
    r.drv.advertise(2, r.now, CameraReadiness::Awake);
    r.drv.advertise(3, r.now, CameraReadiness::Asleep);
    TEST_ASSERT_EQUAL(CameraPresence::Connected, r.set.presence(*r.set.bySlot(1)));
    TEST_ASSERT_EQUAL(CameraPresence::DetectedAwake, r.set.presence(*r.set.bySlot(2)));
    TEST_ASSERT_EQUAL(CameraPresence::DetectedAsleep, r.set.presence(*r.set.bySlot(3)));
    TEST_ASSERT_EQUAL(CameraPresence::NotDetected, r.set.presence(*r.set.bySlot(4)));
    r.drv.advertise(4, r.now); // inside the window still
    r.ac.update(r.now);
    TEST_ASSERT_EQUAL(CameraPresence::Detected, r.set.presence(*r.set.bySlot(4)));
}

// A camera whose bond is lost is not selected, not switched to and
// not waited for; the others are unaffected.
static void a_camera_with_a_lost_bond_is_never_a_candidate()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.add(0x30);
    r.set.setUnusable(1u << 0); // slot 1, the highest priority
    r.present(1, CameraReadiness::Awake);
    r.present(2);

    r.ac.begin();
    r.pump(); // slot 3 unheard: listening continues
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    r.present(3);
    r.pump(); // every usable camera heard: slot 1 is not waited for, nor selected
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.set.detected(*r.set.bySlot(1))); // still shown as present

    r.ac.switchCamera(r.now);
    r.pump();
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(3, r.ac.activeSlot(), "the switch landed on the unusable camera");
    r.ac.switchCamera(r.now);
    r.pump();
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());

    // Removed, the lost bond goes with the record: the slot's next camera is usable.
    TEST_ASSERT_TRUE(r.set.removeSlot(1));
    TEST_ASSERT_EQUAL_UINT8(1, r.add(0x40));
    TEST_ASSERT_TRUE(r.set.usable(*r.set.bySlot(1)));
}

// ---- The detected set and its window ----------------------------------------

static void a_camera_heard_inside_the_window_is_detected_and_stays_so()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.present(1);
    r.start();
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_TRUE(r.detectedAt(0));
    TEST_ASSERT_FALSE(r.detectedAt(1));

    // The second camera is heard late, but inside the window.
    r.now = kW - 1000;
    r.drv.advertise(2, r.now);
    r.ac.update(r.now);
    TEST_ASSERT_TRUE_MESSAGE(r.detectedAt(1), "a camera heard inside the window was not detected");

    // Long after the window, with neither heard since and the link gone: both
    // are still detected. The set does not shrink.
    r.drv.present[1] = false;
    r.drv.loseConnection();
    r.now = 10 * kW;
    r.ac.update(r.now);
    TEST_ASSERT_TRUE_MESSAGE(r.detectedAt(0), "a lost connection removed a camera from the detected set");
    TEST_ASSERT_TRUE_MESSAGE(r.detectedAt(1), "silence removed a camera from the detected set");
    TEST_ASSERT_FALSE(r.set.windowOpen(r.now));
}

static void a_camera_first_heard_after_the_window_is_not_detected()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.present(1);
    r.start();

    // The pass that ends the window still counts what was heard up to it.
    r.now = kW;
    r.ac.update(r.now);
    TEST_ASSERT_FALSE(r.set.windowOpen(r.now));

    r.now = kW + 1;
    for (int i = 0; i < 20; i++)
    {
        r.present(2); // advertising strongly, and reachable
        r.ac.update(r.now);
        r.now += 500;
    }
    TEST_ASSERT_FALSE_MESSAGE(r.detectedAt(1), "a camera first heard after the window was detected");
    TEST_ASSERT_EQUAL(CameraPresence::NotDetected, r.set.presence(*r.set.bySlot(2)));

    // And Switch Camera never lands on it.
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
}

static void a_reading_from_before_the_window_opened_is_not_counted()
{
    Rig r;
    r.add(0x10);
    r.drv.advertise(1, 1000); // heard by an earlier scan, before this window

    r.now = 5000;
    r.set.observe(r.now); // the window opens here
    TEST_ASSERT_FALSE_MESSAGE(r.detectedAt(0), "a reading older than the window detected a camera");

    r.now = 5200;
    r.drv.advertise(1, r.now);
    r.set.observe(r.now);
    TEST_ASSERT_TRUE(r.detectedAt(0));
}

static void the_window_is_open_until_it_has_run_its_length()
{
    Rig r;
    r.add(0x10);
    // Before the first observation it reads open: the scan has everything to hear.
    TEST_ASSERT_TRUE(r.set.windowOpen(123456));

    r.set.observe(1000);
    TEST_ASSERT_TRUE(r.set.windowOpen(1000 + kW - 1));
    TEST_ASSERT_FALSE(r.set.windowOpen(1000 + kW));

    // Closed is closed: no later observation reopens it.
    r.set.observe(1000 + kW);
    r.set.observe(1000 + kW + 5);
    TEST_ASSERT_FALSE(r.set.windowOpen(1000 + kW + 5));
    TEST_ASSERT_FALSE(r.set.windowOpen(1000));
}

// A camera bound in this session is detected by the bind, with no
// window; removing a camera takes it out, and the slot's next record is not
// detected on its predecessor's account.
static void a_bound_camera_is_detected_at_once_and_a_removed_one_is_not()
{
    Rig r;
    r.add(0x10);
    r.set.observe(0);
    r.set.observe(kW); // the window has closed with nothing heard
    TEST_ASSERT_FALSE(r.detectedAt(0));

    TEST_ASSERT_EQUAL_UINT8(2, r.bind(0x20));
    TEST_ASSERT_TRUE_MESSAGE(r.set.detected(*r.set.bySlot(2)), "a camera just bound was not detected");

    TEST_ASSERT_TRUE(r.set.removeSlot(2));
    TEST_ASSERT_EQUAL_UINT8(2, r.add(0x30)); // restored into the freed slot
    TEST_ASSERT_FALSE_MESSAGE(r.set.detected(*r.set.bySlot(2)),
                              "a restored record inherited its slot's detection");
}

// ---- The active camera ------------------------------------------------------

static void run_connects_the_highest_priority_available_camera()
{
    Rig r;
    r.add(0x10); // slot 1, priority 0
    r.add(0x20); // slot 2, priority 1
    r.add(0x30); // slot 3, priority 2

    // The top priority is not available; the two below it are.
    r.present(2);
    r.present(3);

    r.start();
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, r.ac.activeSlot(),
                                    "did not connect the highest-priority available camera");
}

static void with_none_detected_nothing_is_selected_until_one_is_heard_in_the_window()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.add(0x30);

    // None has advertised, so none is DETECTED, though slot 3 is reachable.
    // The selection picks nothing and connects to nothing: no directed connect
    // is spent on a camera that has not been heard.
    r.drv.present[3] = true;

    r.start();
    for (int i = 0; i < 12; i++)
    {
        r.pump();
        r.now += 1500; // past the hold, so a selection would be due
    }
    TEST_ASSERT_TRUE(r.set.windowOpen(r.now));
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, r.ac.activeSlot(), "a camera nobody heard was selected");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.drv.connects, "a connect went to an unheard camera");

    // One is heard, still inside the window: it is selected by the same rule,
    // with no second listening.
    r.present(3);
    r.now += 6000;
    r.pump();
    TEST_ASSERT_EQUAL_UINT8(3, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
}

static void with_none_detected_a_camera_heard_after_the_window_is_never_selected()
{
    Rig r;
    r.add(0x10);
    r.drv.present[1] = true;

    r.start();
    r.now = kW + 1000;
    for (int i = 0; i < 12; i++)
    {
        r.drv.advertise(1, r.now);
        r.pump();
        r.now += 6000;
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, r.ac.activeSlot(), "a camera heard after the window was selected");
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects);
}

static void a_runtime_loss_reconnects_the_same_camera_and_never_switches()
{
    Rig r;
    r.add(0x10); // slot 1, priority 0 -- higher priority
    r.add(0x20); // slot 2, priority 1

    r.present(2);
    r.drv.present[1] = true; // reachable, but not heard in the listening period

    r.start();
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot()); // only slot 2 was detected

    // The higher-priority camera is now detected too, and the held one drops.
    r.drv.advertise(1, r.now);
    r.drv.loseConnection();

    r.now += 1;
    r.ac.update(r.now); // takes the loss, schedules a reconnect
    TEST_ASSERT_TRUE(r.detectedAt(0));
    r.now += 6000;
    r.pump();
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, r.ac.activeSlot(),
                                    "a runtime loss promoted a higher-priority camera");
}

static void a_synchronous_connect_failure_still_backs_off()
{
    // The real driver's connect() blocks and can fail before update() runs
    // again. The failure arrives as an event, so the reconnect backoff still
    // applies and the loop never spins on the same camera.
    struct SyncFail : public FakeDriver
    {
        void connect(const CameraRecord &r, uint32_t, bool) override
        {
            attempt = r.slot;
            connects++;
            pending = true;
            event = CameraLinkEvent::Failed; // Idle already, failed at once
        }
    };
    SyncFail drv;
    CameraDrivers drivers;
    CameraScan scan(drivers);
    CameraSet set(scan, kW);
    ActiveCamera ac(set, drivers);
    drivers.add(drv);
    drv.scan = &scan;
    drv.set = &set;
    BleBond b;
    uint8_t raw[kCameraBondBytes];
    const uint8_t n = b.pack(raw);
    set.add(CameraModel::GoPro, raw, n, "A", "A");

    ac.begin();
    uint32_t now = 0;
    for (int i = 0; i < 50; i++) // half a second, the camera heard throughout
    {
        drv.advertise(1, now);
        ac.update(now);
        now += 10;
    }
    TEST_ASSERT_TRUE_MESSAGE(drv.connects <= 2, "a synchronously failing connect was retried in a loop");
}

// The selection's listening: nothing is selected while a camera that could be
// is still unheard, until the listening bound; hearing every one ends it early.
static void selection_waits_for_every_camera_or_t_boot()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.add(0x30);
    r.present(2);
    r.present(3); // slot 1, the highest priority, is silent

    r.ac.begin();
    for (uint32_t t = 0; t < kTBoot; t += 500)
    {
        r.ac.update(r.now);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, r.ac.activeSlot(), "selected before the listening bound with a camera unheard");
        r.now += 500;
        r.drv.advertise(2, r.now);
        r.drv.advertise(3, r.now);
    }
    r.pump();
    TEST_ASSERT_TRUE(r.ac.listening() == false);
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());

    // Every camera heard: listening ends at once.
    Rig q;
    q.add(0x10);
    q.add(0x20);
    q.present(1);
    q.present(2);
    q.ac.begin();
    q.pump();
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, q.ac.activeSlot(), "listening outlasted hearing every camera");
}

// The higher-priority camera asleep and the next awake selects the
// awake one; only asleep cameras select the highest-priority one; a camera whose
// readiness is unknown ranks as awake.
static void selection_prefers_an_awake_camera_and_unknown_ranks_as_awake()
{
    {
        Rig r;
        r.add(0x10);
        r.add(0x20);
        r.add(0x30);
        r.present(1, CameraReadiness::Asleep);
        r.present(2, CameraReadiness::Awake);
        r.present(3, CameraReadiness::Awake);
        r.start();
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, r.ac.activeSlot(), "an asleep camera outranked an awake one");
    }
    {
        Rig r;
        r.add(0x10);
        r.add(0x20);
        r.present(1, CameraReadiness::Asleep);
        r.present(2, CameraReadiness::Asleep);
        r.start();
        TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
        TEST_ASSERT_TRUE_MESSAGE(r.ac.connected(), "the asleep camera was not woken and connected");
    }
    {
        Rig r;
        r.add(0x10);
        r.add(0x20);
        r.present(1, CameraReadiness::Unknown);
        r.present(2, CameraReadiness::Awake);
        r.start();
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, r.ac.activeSlot(), "unknown readiness ranked below awake");
    }
}

// A camera first heard after the listening, while another was selected,
// is not selected; it is a Switch Camera candidate.
static void a_camera_heard_after_t_boot_is_not_selected_but_can_be_switched_to()
{
    Rig r;
    r.add(0x10); // slot 1, higher priority, silent through the listening bound
    r.add(0x20);
    r.drv.present[1] = true;
    r.present(2);
    r.start();
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());

    r.drv.advertise(1, r.now, CameraReadiness::Awake);
    for (int i = 0; i < 10; i++)
    {
        r.pump();
        r.now += 1000;
        r.drv.advertise(1, r.now);
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, r.ac.activeSlot(), "a late camera took over the selection");

    r.ac.switchCamera(r.now);
    r.pump();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
}

// Selection is immediate and does not wait for the connection. A
// selected camera that fails to connect is tried again, never the next one.
static void a_selected_camera_that_fails_to_connect_is_tried_again_not_replaced()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.drv.advertise(1, r.now); // heard, but its connect fails
    r.present(2);

    r.ac.begin();
    r.ac.update(r.now);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, r.ac.activeSlot(), "selection waited for the connection");
    for (int i = 0; i < 6; i++)
    {
        r.pump();
        r.now += 6000;
        r.drv.advertise(1, r.now);
        r.drv.advertise(2, r.now);
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, r.ac.activeSlot(), "a failed connect moved on to another camera");
    TEST_ASSERT_EQUAL_UINT8(1, r.drv.attempt);
    TEST_ASSERT_FALSE(r.ac.connected());
}

// Removing the active camera leaves no active camera; with another
// available and awake it is then selected and connected, and with none nothing
// is selected until one appears.
static void removing_the_active_camera_selects_again_over_what_remains()
{
    Rig r;
    r.add(0x10);
    r.add(0x20);
    r.present(1);
    r.present(2, CameraReadiness::Awake);
    r.start();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    const uint32_t d0 = r.drv.disconnects;

    r.ac.clearActive();
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(d0 + 1, r.drv.disconnects, "the removed camera's link was kept");
    r.set.removeSlot(1);
    r.drv.advertise(2, r.now, CameraReadiness::Awake);
    r.pump();
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());

    r.ac.clearActive();
    r.set.removeSlot(2);
    for (int i = 0; i < 4; i++)
    {
        r.pump();
        r.now += 6000;
    }
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    TEST_ASSERT_FALSE(r.ac.connected());
}

// ---- Switch Camera ----------------------------------------------------------

static void switch_cycles_the_available_cameras_and_wraps()
{
    Rig r;
    r.add(0x10); // A, slot 1
    r.add(0x20); // B, slot 2
    r.add(0x30); // C, slot 3
    for (uint8_t s = 1; s <= 3; s++)
        r.present(s);

    r.start();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot()); // A is highest priority

    const uint32_t d0 = r.drv.disconnects;
    r.ac.switchCamera(r.now);
    r.now += 1;
    r.ac.update(r.now);
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());
    r.ac.switchCamera(r.now);
    r.now += 1;
    r.ac.update(r.now);
    TEST_ASSERT_EQUAL_UINT8(3, r.ac.activeSlot());
    r.ac.switchCamera(r.now);
    r.now += 1;
    r.ac.update(r.now);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, r.ac.activeSlot(), "the switch did not wrap to the first camera");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(d0 + 3, r.drv.disconnects, "each switch disconnects the camera it leaves");
}

static void switch_skips_a_camera_that_was_never_detected()
{
    Rig r;
    r.add(0x10); // A, active
    r.add(0x20); // B, never heard this power-up
    r.add(0x30); // C, detected
    r.present(1);
    r.present(3);

    r.start();
    r.ac.switchCamera(r.now);
    r.now += 1;
    r.ac.update(r.now);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(3, r.ac.activeSlot(), "switch did not skip the undetected camera");
}

// Switch Camera: a detected camera that has since gone is still in the cycle.
// The press lands on it, it is the active camera and reads not connected, the
// bridge keeps trying it under the reconnect backoff, and the next press moves
// on.
static void switch_steps_onto_a_detected_camera_that_has_gone_silent()
{
    Rig r;
    r.add(0x10); // A, active
    r.add(0x20); // B, detected, then switched off
    r.add(0x30); // C, detected
    for (uint8_t s = 1; s <= 3; s++)
        r.present(s);
    r.start();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());

    r.drv.present[2] = false; // B is gone, and has been silent past the window
    r.now = 2 * kW;
    r.ac.update(r.now);

    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, r.ac.activeSlot(), "the switch skipped a detected camera that is offline");
    r.now += 1;
    r.ac.update(r.now);
    TEST_ASSERT_FALSE(r.ac.connected());

    // It is tried again, the same camera, and never replaced by the bridge.
    const uint32_t c0 = r.drv.connects;
    for (int i = 0; i < 4; i++)
    {
        r.now += 6000;
        r.pump();
    }
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT8(2, r.drv.attempt);
    TEST_ASSERT_TRUE_MESSAGE(r.drv.connects > c0, "an offline active camera was not retried");

    // The next press moves on to C, which answers.
    r.ac.switchCamera(r.now);
    r.now += 1;
    r.ac.update(r.now);
    TEST_ASSERT_EQUAL_UINT8(3, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());

    // And the cycle still holds B: C, A, B.
    r.ac.switchCamera(r.now);
    r.now += 1;
    r.ac.update(r.now);
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());
}

// Switch Camera: the selection moves on the press and does not wait for the
// connection. A second press while the first camera's connect is still in the
// air leaves that camera -- its driver is told to drop, which is where the real
// drivers give the dial up (BleCentral::abandonDial) -- and the camera landed
// on is the one connected. The camera passed over is never held and its
// attempt is never answered for.
static void a_press_during_a_connect_abandons_it_and_moves_on()
{
    Rig r;
    r.add(0x10); // A, active
    r.add(0x20); // B, detected, slow or gone
    r.add(0x30); // C, detected
    for (uint8_t s = 1; s <= 3; s++)
        r.present(s);
    r.start();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());

    // First press: B is the active camera at once, before any pass has run.
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, r.ac.activeSlot(), "the selection waited for a pass");
    TEST_ASSERT_TRUE(r.ac.linkState() == CameraLinkState::Connecting);
    TEST_ASSERT_FALSE(r.ac.connected());

    // Second press, with B's connect unresolved: no pass in between.
    const uint32_t d0 = r.drv.disconnects;
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(3, r.ac.activeSlot(), "a press during a connect did not move the selection");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(d0 + 1, r.drv.disconnects, "the camera passed over was not dropped");
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(3, r.drv.attempt, "the connect in the air is not the selected camera's");

    r.now += 1;
    r.ac.update(r.now);
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(3, r.drv.held, "the camera passed over ended up held");

    // Three presses with no pass between them go round the whole cycle.
    r.ac.switchCamera(r.now);
    r.ac.switchCamera(r.now);
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(3, r.ac.activeSlot());
}

static void switch_with_no_other_detected_keeps_the_connection()
{
    Rig r;
    r.add(0x10); // A, the only detected camera
    r.add(0x20); // B, never detected
    r.present(1);

    r.start();
    const uint32_t d0 = r.drv.disconnects;

    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, r.ac.activeSlot(), "a no-candidate switch changed the active camera");
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(d0, r.drv.disconnects, "a no-candidate switch dropped the connection");
}

static void switch_connects_an_asleep_camera_that_is_advertising()
{
    Rig r;
    r.add(0x10); // A, active
    r.add(0x20); // B, asleep but advertising slowly: heard in the window, so detected
    r.present(1);
    r.present(2);

    r.start();
    r.ac.switchCamera(r.now);
    r.now += 1;
    r.ac.update(r.now);
    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());
    TEST_ASSERT_TRUE_MESSAGE(r.ac.connected(), "the switch did not wake and connect the asleep camera");
}

// ---- The scan hears an address while another is connected -------------------

static void hearing_another_camera_while_connected_changes_nothing()
{
    Rig r;
    r.add(0x10); // slot 1, held
    r.add(0x20); // slot 2, priority just below
    r.present(1);
    r.drv.present[2] = true;

    r.start();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    const uint32_t connects = r.drv.connects;
    const uint32_t disconnects = r.drv.disconnects;

    // The other paired camera advertises, repeatedly and strongly.
    for (int i = 0; i < 20; i++)
    {
        r.drv.advertise(2, r.now);
        r.ac.update(r.now);
        r.now += 100;
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, r.ac.activeSlot(), "an advertisement moved the active camera");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(connects, r.drv.connects, "an advertisement triggered a connect");
    TEST_ASSERT_EQUAL_UINT32(disconnects, r.drv.disconnects);
    TEST_ASSERT_TRUE(r.detectedAt(1)); // inside the window it is detected, and that is all
}

// ---- The reconnect backoff, on its own --------------------------------------

static void the_backoff_doubles_to_the_ceiling_and_resets_on_success()
{
    EscalatingBackoff b(1000, 5000);
    TEST_ASSERT_TRUE(b.due(0)); // a fresh start is due at once
    b.failed(0);
    TEST_ASSERT_FALSE(b.due(999));
    TEST_ASSERT_TRUE(b.due(1000));
    b.failed(1000);
    TEST_ASSERT_FALSE(b.due(2999));
    TEST_ASSERT_TRUE(b.due(3000)); // 2 s
    b.failed(3000);
    TEST_ASSERT_TRUE(b.due(7000)); // 4 s
    b.failed(7000);
    TEST_ASSERT_FALSE(b.due(11999));
    TEST_ASSERT_TRUE(b.due(12000)); // capped 5 s
    b.failed(12000);
    TEST_ASSERT_TRUE(b.due(17000)); // stays 5 s
    b.reset();
    TEST_ASSERT_TRUE(b.due(17001));
    b.hold(17001);
    TEST_ASSERT_FALSE(b.due(17002));
    TEST_ASSERT_TRUE(b.due(18001));
    TEST_ASSERT_EQUAL_UINT8(0, b.failures()); // a hold is not a failure
}

// ---- an unanswered dial, redialled inside the connect's own bound ------------

static void only_an_unanswered_dial_is_redialled_and_never_past_the_bound()
{
    // Given up inside the first second: the redial gets what is left, whole.
    TEST_ASSERT_EQUAL_UINT8(4, redialTimeoutS(kDialNotEstablished, 1, 720, 5));
    TEST_ASSERT_EQUAL_UINT8(3, redialTimeoutS(kDialNotEstablished, 2, 1440, 5));
    // The last dial of the connect has been made.
    TEST_ASSERT_EQUAL_UINT8(0, redialTimeoutS(kDialNotEstablished, kDialsPerConnect, 2160, 5));
    // Less than a second left is no dial at all, and the bound is never passed.
    TEST_ASSERT_EQUAL_UINT8(0, redialTimeoutS(kDialNotEstablished, 1, 4001, 5));
    TEST_ASSERT_EQUAL_UINT8(0, redialTimeoutS(kDialNotEstablished, 1, 5000, 5));
    TEST_ASSERT_EQUAL_UINT8(0, redialTimeoutS(kDialNotEstablished, 1, 9000, 5));
    // A timeout (BLE_HS_ETIMEOUT, 13) or any other failure is the answer.
    TEST_ASSERT_EQUAL_UINT8(0, redialTimeoutS(13, 1, 720, 5));
}

// ---- a client, and so an attribute table, per camera ------------------------

// A camera keeps a link the bridge's restart dropped until the supervision
// timeout ends it: the first dial of a power-up waits that out, and no later one.
static void no_dial_before_the_supervision_timeout_after_boot()
{
    TEST_ASSERT_EQUAL_UINT32(kBootDialHoldMs, bootDialWaitMs(0));
    TEST_ASSERT_EQUAL_UINT32(kBootDialHoldMs - 300, bootDialWaitMs(300));
    TEST_ASSERT_EQUAL_UINT32(1, bootDialWaitMs(kBootDialHoldMs - 1));
    TEST_ASSERT_EQUAL_UINT32(0, bootDialWaitMs(kBootDialHoldMs));
    // Past 49 days a 32-bit millisecond count would wrap and hold again.
    TEST_ASSERT_EQUAL_UINT32(0, bootDialWaitMs(0x100000000ULL + 5));
}

static void a_camera_keeps_its_client_and_the_one_used_longest_ago_is_given_up()
{
    ClientTables t;
    const BleBond a = bondAt(0xA1), b = bondAt(0xB2), c = bondAt(0xC3);
    // Nothing is held before a connect completes; a dial that fails picks the same client again.
    const uint8_t ia = t.pick(a);
    TEST_ASSERT_FALSE(t.holds(ia, a));
    TEST_ASSERT_EQUAL_UINT8(ia, t.pick(a));
    t.connected(ia, a);
    TEST_ASSERT_TRUE(t.holds(ia, a));
    // The second camera takes the other client.
    const uint8_t ib = t.pick(b);
    TEST_ASSERT_NOT_EQUAL(ia, ib);
    t.connected(ib, b);
    // Each then reconnects on its own, table held; a is now the older.
    TEST_ASSERT_EQUAL_UINT8(ia, t.pick(a));
    TEST_ASSERT_TRUE(t.holds(ia, a));
    t.connected(ia, a);
    TEST_ASSERT_EQUAL_UINT8(ib, t.pick(b));
    TEST_ASSERT_TRUE(t.holds(ib, b));
    t.connected(ib, b);
    // A third camera takes a's client, which keeps a's table until the dial completes.
    TEST_ASSERT_EQUAL_UINT8(ia, t.pick(c));
    TEST_ASSERT_FALSE(t.holds(ia, c));
    TEST_ASSERT_TRUE(t.holds(ia, a));
    // Completed: a's table is gone, b's is not, and a now displaces b.
    t.connected(ia, c);
    TEST_ASSERT_FALSE(t.holds(ia, a));
    TEST_ASSERT_TRUE(t.holds(ia, c));
    TEST_ASSERT_TRUE(t.holds(ib, b));
    TEST_ASSERT_EQUAL_UINT8(ib, t.pick(a));
}

// ---- the bond layout, and detection's filter on the table it feeds ---------

// What a key store answers from while the host is down (BleBonds): the last
// reading, whole. An empty list holds nothing and has no first entry.
static void the_bond_list_answers_from_its_last_reading()
{
    BondList list;
    BleBond out;
    BleBond b[BondList::kEntries + 1];
    for (uint8_t i = 0; i <= BondList::kEntries; i++)
    {
        b[i].addr[0] = (uint8_t)(0x10 + i);
        b[i].type = 1;
    }
    TEST_ASSERT_EQUAL_UINT8(0, list.count());
    TEST_ASSERT_FALSE(list.holds(b[0]));
    TEST_ASSERT_FALSE(list.at(0, out));

    TEST_ASSERT_TRUE(list.push(b[0]));
    TEST_ASSERT_TRUE(list.push(b[1]));
    TEST_ASSERT_EQUAL_UINT8(2, list.count());
    TEST_ASSERT_TRUE(list.holds(b[0]));
    TEST_ASSERT_TRUE(list.holds(b[1]));
    TEST_ASSERT_FALSE(list.holds(b[2]));
    TEST_ASSERT_TRUE(list.at(1, out));
    TEST_ASSERT_TRUE(out == b[1]);
    TEST_ASSERT_FALSE_MESSAGE(list.at(2, out), "an index equal to the count was answered");

    // A different type on the same address is a different peer.
    BleBond other = b[0];
    other.type = 0;
    TEST_ASSERT_FALSE(list.holds(other));

    // A new reading replaces the old one whole, and a ninth bond is refused.
    list.clear();
    TEST_ASSERT_EQUAL_UINT8(0, list.count());
    TEST_ASSERT_FALSE_MESSAGE(list.holds(b[0]), "a bond the new reading lacks was kept");
    for (uint8_t i = 1; i <= BondList::kEntries; i++)
    {
        TEST_ASSERT_TRUE(list.push(b[i]));
    }
    TEST_ASSERT_EQUAL_UINT8(BondList::kEntries, list.count());
    TEST_ASSERT_TRUE(list.holds(b[BondList::kEntries]));
    TEST_ASSERT_FALSE_MESSAGE(list.push(b[0]), "a ninth bond was taken");
    TEST_ASSERT_EQUAL_UINT8(BondList::kEntries, list.count());
    TEST_ASSERT_FALSE(list.holds(b[0]));
}

static void a_bond_packs_and_unpacks_through_a_record_and_the_seen_table_answers()
{
    BleBond b;
    const uint8_t addr[6] = {0x79, 0x12, 0x0B, 0x38, 0xCC, 0xE6};
    memcpy(b.addr, addr, 6);
    b.type = 1; // static random

    uint8_t raw[kCameraBondBytes];
    TEST_ASSERT_EQUAL_UINT8(kCameraBondBytes, b.pack(raw));
    CameraDrivers drivers;
    CameraScan scan(drivers);
    CameraSet set(scan, kW);
    const uint8_t slot = set.add(CameraModel::GoPro, raw, kCameraBondBytes, "x", "X");
    BleBond back;
    TEST_ASSERT_TRUE(BleBond::unpack(*set.bySlot(slot), back));
    TEST_ASSERT_TRUE(back == b);

    SeenTable seen;
    seen.watch(set.bySlot(slot), 1);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(SeenTable::kNever, seen.msSince(b, 500),
                                     "a watched address answered before it was ever heard");
    seen.note(b, 100);
    TEST_ASSERT_EQUAL_UINT32(400, seen.msSince(b, 500));
    seen.note(b, 450);
    TEST_ASSERT_EQUAL_UINT32(50, seen.msSince(b, 500));

    // A different type on the same address is a different peer.
    BleBond other = b;
    other.type = 0;
    TEST_ASSERT_EQUAL_UINT32(SeenTable::kNever, seen.msSince(other, 500));

    // Readiness is the last advertisement's word, and Unknown for a peer never heard.
    TEST_ASSERT_EQUAL(CameraReadiness::Unknown, seen.readiness(b));
    seen.note(b, 460, CameraReadiness::Asleep);
    TEST_ASSERT_EQUAL(CameraReadiness::Asleep, seen.readiness(b));
    seen.watch(set.bySlot(slot), 1);
    TEST_ASSERT_EQUAL_MESSAGE(CameraReadiness::Asleep, seen.readiness(b), "a republish forgot the readiness");
    TEST_ASSERT_EQUAL(CameraReadiness::Unknown, seen.readiness(other));
}

static void a_camera_of_another_family_is_detected_but_never_a_candidate()
{
    // The bench case this exists for: an Osmo Nano in the set beside the GoPro,
    // there to be HEARD (detection is an address match, so it answers for a
    // camera of any model) and never to be connected -- this rig's image
    // carries no Nano driver, so the Nano is a model it does not serve.
    //
    // Selection skips it, so the driver is never even asked. That is the point:
    // a refusal the selector cannot see does not advance the selector.
    Rig r;
    r.add(0x10);                        // slot 1, a GoPro, not advertising
    r.add(0x20, CameraModel::OsmoNano); // slot 2, the Nano
    r.present(2);                       // advertising, and reachable if it were tried

    r.ac.begin();
    r.ac.update(r.now);
    TEST_ASSERT_TRUE_MESSAGE(r.detectedAt(1),
                             "an advertising camera of another model was not detected");

    for (uint8_t i = 0; i < 4; i++)
    {
        r.present(2); // it keeps advertising
        r.pump();
        r.now += 60000; // and past any backoff, so every attempt is due
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, r.ac.activeSlot(),
                                    "the bridge selected a camera of a family it cannot serve");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.drv.refusedByFamily,
                                     "selection offered the driver a record it cannot serve");
    // Nor was the unheard GoPro tried: with nothing eligible detected, the
    // selection picks nothing.
    TEST_ASSERT_EQUAL_UINT32(0, r.drv.connects);
}

static void the_driver_refuses_a_record_of_another_family_put_to_it_directly()
{
    // Defence in depth, tested where it lives rather than through the selector.
    // Whatever asks -- a future selection path, a bench key, a driver registry
    // that gets its table wrong -- the driver is the last word, and it answers
    // with an event so the caller is not left waiting.
    Rig r;
    CameraRecord nano = recordAt(0x30);
    nano.slot = 3;
    nano.model = CameraModel::OsmoNano;

    TEST_ASSERT_FALSE_MESSAGE(r.drv.canServe(nano), "canServe accepted another family");
    r.drv.connect(nano, r.now, /*wakeFirst=*/false);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.drv.refusedByFamily, "the refusal never ran");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.drv.connects, "a connection was opened to it");

    CameraLinkEvent ev = CameraLinkEvent::Connected;
    TEST_ASSERT_TRUE_MESSAGE(r.drv.takeLinkEvent(ev), "the refusal raised no event");
    TEST_ASSERT_EQUAL_MESSAGE(CameraLinkEvent::Failed, ev, "a refusal was not a failure");
}

static void an_unservable_camera_higher_in_the_order_never_starves_a_servable_one()
{
    // The defect the eligibility filter exists for. Both cameras advertise; the
    // Nano is higher priority, so nextDetectedAfter names it first. With the
    // rule only in the driver, chooseTarget returned it every pass -- the
    // available branch returns before the priority walk, so the selectIndex_
    // that a Failed advances was never read -- and the GoPro below it was never
    // attempted at all.
    Rig r;
    r.add(0x20, CameraModel::OsmoNano); // slot 1, highest priority
    r.add(0x10);                        // slot 2, the GoPro
    r.present(1);
    r.present(2);

    r.start();

    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, r.ac.activeSlot(),
                                    "the servable camera was never reached");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.drv.connects, "the GoPro was not the one connected");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.drv.refusedByFamily, "the Nano was offered to the driver");
}

static void switch_camera_skips_a_camera_the_driver_cannot_serve()
{
    // Switch Camera wraps to the next AVAILABLE camera; an available camera no
    // driver can open is not a candidate, so the press wraps past it. Without
    // this the press committed the bridge to the Nano and only a second press
    // escaped.
    Rig r;
    r.add(0x10);                        // slot 1, the GoPro: the active one
    r.add(0x20, CameraModel::OsmoNano); // slot 2, available and unservable
    r.add(0x11);                        // slot 3, a second GoPro
    r.present(1);
    r.present(2);
    r.present(3);

    r.start();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());

    r.ac.switchCamera(r.now);
    r.pump();
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(3, r.ac.activeSlot(), "the switch did not skip the Nano");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.drv.refusedByFamily,
                                     "the switch offered the driver a record it cannot serve");
}

// ---- The record's model chooses the driver -------------------------

static void the_registry_holds_one_driver_per_model()
{
    FakeDriver gopro;
    FakeDriver nano;
    FakeDriver secondGoPro;
    CameraDrivers drivers;
    nano.family = CameraModel::OsmoNano;

    TEST_ASSERT_TRUE(drivers.add(gopro));
    TEST_ASSERT_TRUE(drivers.add(nano));
    TEST_ASSERT_EQUAL_UINT8(2, drivers.count());

    // A second driver for a model already registered would make "the driver for
    // this record" depend on registration order, which is not a rule anyone
    // could read off a record.
    TEST_ASSERT_FALSE_MESSAGE(drivers.add(secondGoPro), "two drivers claimed one model");
    TEST_ASSERT_EQUAL_UINT8(2, drivers.count());

    CameraRecord goproRec;
    goproRec.slot = 1;
    goproRec.model = CameraModel::GoPro;
    CameraRecord nanoRec;
    nanoRec.slot = 2;
    nanoRec.model = CameraModel::OsmoNano;
    CameraRecord unknown;
    unknown.slot = 3;
    unknown.model = CameraModel::Unknown;

    TEST_ASSERT_EQUAL_PTR(&gopro, drivers.forRecord(goproRec));
    TEST_ASSERT_EQUAL_PTR(&nano, drivers.forRecord(nanoRec));
    TEST_ASSERT_NULL(drivers.forRecord(unknown));

    // CameraServing, which is the whole of what the set asks.
    TEST_ASSERT_TRUE(drivers.canServe(goproRec));
    TEST_ASSERT_TRUE(drivers.canServe(nanoRec));
    TEST_ASSERT_FALSE(drivers.canServe(unknown));
}

static void each_camera_is_connected_by_the_driver_its_model_names()
{
    TwoModelRig r;
    r.add(0x20, CameraModel::OsmoNano); // slot 1, highest priority
    r.add(0x10, CameraModel::GoPro);    // slot 2
    r.present(1, CameraModel::OsmoNano);
    r.present(2, CameraModel::GoPro);

    r.start();

    // Highest priority wins, and it is the NANO's driver that was asked -- the
    // case the single-driver image could not reach at all, because a Nano
    // record was ineligible however the set was arranged.
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.nano.connects, "the Nano's driver was not the one used");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.gopro.connects, "the GoPro's driver was asked as well");
    TEST_ASSERT_EQUAL_PTR(&r.nano, r.ac.driver());
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.nano.refusedByFamily, "a record reached the wrong driver");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, r.gopro.refusedByFamily, "a record reached the wrong driver");
}

static void a_switch_across_models_leaves_exactly_one_connection()
{
    // The bridge holds ONE camera connection at a time, whatever serves it.
    // Across two drivers that is not automatic: the camera being left and the
    // camera being taken are held by different objects, so the drop has to be
    // aimed at the one that has it.
    TwoModelRig r;
    r.add(0x10, CameraModel::GoPro);    // slot 1, the active one
    r.add(0x20, CameraModel::OsmoNano); // slot 2
    r.present(1, CameraModel::GoPro);
    r.present(2, CameraModel::OsmoNano);

    r.start();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_PTR(&r.gopro, r.ac.driver());

    r.ac.switchCamera(r.now);
    r.pump();

    TEST_ASSERT_EQUAL_UINT8(2, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_PTR(&r.nano, r.ac.driver());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.gopro.disconnects, "the camera left was not dropped");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, r.nano.connects, "the camera taken was not connected");
    TEST_ASSERT_EQUAL_MESSAGE(CameraLinkState::Idle, r.gopro.ls, "two connections were held at once");
}

static void the_set_publishes_its_addresses_as_the_scans_filter()
{
    Rig r;
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, r.watched().count(), "an empty set published an address");
    r.add(0x10);
    r.add(0x20);
    r.add(0x30);
    TEST_ASSERT_EQUAL_UINT8(3, r.watched().count());

    BleBond second;
    TEST_ASSERT_TRUE(BleBond::unpack(*r.set.bySlot(2), second));
    TEST_ASSERT_TRUE_MESSAGE(r.watchedAt(1) == second, "the set published an address it does not hold");

    // Remove takes the address out of the filter with the record: an unpaired
    // camera's advertisement is nothing to the bridge.
    TEST_ASSERT_TRUE(r.set.removeSlot(2));
    TEST_ASSERT_EQUAL_UINT8(2, r.watched().count());
    TEST_ASSERT_FALSE_MESSAGE(r.watchedAt(0) == second, "a removed camera stayed in the filter");
    TEST_ASSERT_FALSE_MESSAGE(r.watchedAt(1) == second, "a removed camera stayed in the filter");
}

static void an_unpaired_camera_is_never_recorded_and_never_crowds_out_a_paired_one()
{
    const CameraRecord mine = recordAt(0x10);
    SeenTable seen;
    seen.watch(&mine, 1);

    const BleBond me = bondAt(0x10);
    TEST_ASSERT_TRUE(seen.note(me, 100));
    TEST_ASSERT_EQUAL_UINT32(400, seen.msSince(me, 500));

    // An unpaired camera advertising at close range never appears, however hard
    // it advertises.
    const BleBond stranger = bondAt(0xEE);
    for (uint16_t i = 0; i < 100; i++)
    {
        TEST_ASSERT_FALSE(seen.note(stranger, (uint32_t)(200 + i)));
    }
    TEST_ASSERT_EQUAL_UINT32(SeenTable::kNever, seen.msSince(stranger, 500));

    // And the reason the filter is a filter and not a courtesy: a table sized
    // for the set would otherwise be full of strangers -- a dozen GoPros in
    // range at a race meeting -- and the user's own camera, still advertising,
    // would read unavailable and could be neither selected nor switched to.
    for (uint8_t i = 0; i < SeenTable::kEntries + 4; i++)
    {
        seen.note(bondAt((uint8_t)(0xA0 + i)), 300);
    }
    TEST_ASSERT_TRUE_MESSAGE(seen.note(me, 450), "the set's own camera was crowded out by strangers");
    TEST_ASSERT_EQUAL_UINT32(50, seen.msSince(me, 500));
}

static void republishing_the_set_keeps_what_was_already_heard_and_forgets_what_left()
{
    const CameraRecord rec[2] = {recordAt(0x10), recordAt(0x20)};
    SeenTable seen;
    seen.watch(rec, 1);
    seen.note(bondAt(0x10), 100);

    // Pairing a second camera republishes the whole filter. The first camera
    // must not read as gone because of it -- W is seconds, and a republish is
    // not an advertisement.
    seen.watch(rec, 2);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(400, seen.msSince(bondAt(0x10), 500),
                                     "pairing a second camera forgot the first was present");
    TEST_ASSERT_EQUAL_UINT32(SeenTable::kNever, seen.msSince(bondAt(0x20), 500));

    // Removing the first forgets it: it is not one of the set's addresses now.
    seen.watch(&rec[1], 1);
    TEST_ASSERT_EQUAL_UINT32(SeenTable::kNever, seen.msSince(bondAt(0x10), 500));
    TEST_ASSERT_FALSE(seen.note(bondAt(0x10), 600));

    // And pairing that camera again starts from nothing: a record that comes
    // back must earn its availability from a FRESH advertisement, never from
    // what the table remembers of the camera it replaced in the slot.
    seen.watch(rec, 2);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(SeenTable::kNever, seen.msSince(bondAt(0x10), 700),
                                     "a re-paired camera inherited its old observation history");
    seen.note(bondAt(0x10), 700);
    TEST_ASSERT_EQUAL_UINT32(100, seen.msSince(bondAt(0x10), 800));
}

static void the_filter_skips_free_slots_and_holds_no_more_than_the_table()
{
    // The set publishes the whole slot array, free slots included; a free slot
    // is not an address.
    CameraRecord slots[kCameraSlots];
    slots[3] = recordAt(0x40);
    SeenTable seen;
    seen.watch(slots, kCameraSlots);
    TEST_ASSERT_TRUE(seen.note(bondAt(0x40), 100));
    TEST_ASSERT_FALSE_MESSAGE(seen.note(bondAt(0x00), 100), "a free slot was taken for an address");

    // The storage bound holds whatever it is given: the table keeps kEntries.
    CameraRecord many[SeenTable::kEntries + 4];
    for (uint8_t i = 0; i < SeenTable::kEntries + 4; i++)
        many[i] = recordAt((uint8_t)(0xB0 + i));
    seen.watch(many, SeenTable::kEntries + 4);
    TEST_ASSERT_TRUE(seen.note(bondAt(0xB0), 200));
    TEST_ASSERT_FALSE_MESSAGE(seen.note(bondAt((uint8_t)(0xB0 + SeenTable::kEntries)), 200),
                              "the table took more addresses than it has entries");
}

// A bench defect, as a test. A sleeping Nano at priority 1 and an awake GoPro
// at priority 2: read passively the Nano's readiness is Unknown, the selection
// ranks Unknown as awake, and the Nano is selected -- correct by the selection
// rule, and not what the pilot expects: a camera left asleep is passed over for
// the awake one. Read passively, a sleeping Nano looks awake, and this is what
// that looks like from the selection side.
static void a_sleeping_nano_outranks_an_awake_gopro_when_readiness_is_unseen()
{
    Rig r;
    r.add(0x10, CameraModel::OsmoNano); // priority 1
    r.add(0x20, CameraModel::GoPro);    // priority 2

    // What a PASSIVE scan sees of each: the Nano asleep reads Unknown, because
    // the byte that says so never arrives; the GoPro's awake bit does arrive.
    r.present(1, CameraReadiness::Unknown);
    r.present(2, CameraReadiness::Awake);

    // Unknown is not Asleep, so the walk returns at the first eligible record.
    r.set.observe(r.now);
    const CameraRecord *pick = r.set.selectActive(nullptr);
    TEST_ASSERT_NOT_NULL(pick);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, pick->slot,
                                    "Unknown readiness stopped ranking as awake");

    // Seen for what it is -- asleep -- the awake camera below it wins. This is
    // all RUN_LISTEN adds, and it needs no new rule: the selection already
    // prefers awake; a passive scan simply never has the reading.
    r.present(1, CameraReadiness::Asleep);
    pick = r.set.selectActive(nullptr);
    TEST_ASSERT_NOT_NULL(pick);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, pick->slot,
                                    "an awake camera lost to one reported asleep");
}

// The window is set-derived. A GoPro-only bridge never raises it, and a
// record that could never be selected does not raise it either -- eligibility is
// selectable(), the same rule every other walk uses.
static void only_an_eligible_record_of_a_needy_model_raises_the_active_window()
{
    Rig r;
    r.add(0x10, CameraModel::GoPro);
    TEST_ASSERT_FALSE_MESSAGE(r.set.needsActiveReadiness(nullptr),
                              "a GoPro-only set asked for an active scan");

    const uint8_t nano = r.add(0x20, CameraModel::OsmoNano);
    TEST_ASSERT_TRUE(r.set.needsActiveReadiness(nullptr));

    // A record whose bond the key store no longer holds is never chosen,
    // so it must not drag the radio active on its own account.
    r.set.setUnusable((uint8_t)(1u << (nano - 1)));
    TEST_ASSERT_FALSE_MESSAGE(r.set.needsActiveReadiness(nullptr),
                              "a bond-lost record raised the active scan");

    // And a model no driver in the image serves is not eligible either.
    r.set.setUnusable(0);
    r.drv.family = CameraModel::GoPro;
    TEST_ASSERT_FALSE_MESSAGE(r.set.needsActiveReadiness(&r.drivers),
                              "an unservable record raised the active scan");
}

// RUN_LISTEN is the selection's listening period and nothing more. It does not
// extend the period, it does not reopen after a selection, and a late selection
// keeps the passive policy deliberately -- that can happen in flight.
static void the_active_window_closes_with_the_listening_period()
{
    Rig r;
    r.add(0x10, CameraModel::OsmoNano);
    r.drv.family = CameraModel::OsmoNano;

    TEST_ASSERT_FALSE_MESSAGE(r.ac.wantsActiveReadiness(),
                              "the window was open before RUN was entered");
    r.ac.begin();
    r.ac.update(r.now);
    TEST_ASSERT_TRUE_MESSAGE(r.ac.wantsActiveReadiness(),
                             "the listening period did not raise the window");

    // The listening bound elapses with the camera unheard: the period ends, and so does the
    // window, whether or not anything was selected.
    r.now += kTBoot;
    r.ac.update(r.now);
    TEST_ASSERT_FALSE(r.ac.listening());
    TEST_ASSERT_FALSE_MESSAGE(r.ac.wantsActiveReadiness(),
                              "the scan kept transmitting past the listening bound");

    // A camera heard afterwards is selected under the PASSIVE policy, and the
    // window stays shut. Nothing was selectable when the period ended, so
    // ActiveCamera is holding under the reconnect backoff: let it come due, or
    // the selection this asserts about never runs.
    r.now += 1100; // past the 1 s backoff base
    r.present(1);
    r.pump();
    TEST_ASSERT_EQUAL_UINT8(1, r.ac.activeSlot());
    TEST_ASSERT_FALSE_MESSAGE(r.ac.wantsActiveReadiness(),
                              "a late selection reopened the active window");
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(eight_cameras_fill_the_slots_then_a_ninth_is_set_full);
    RUN_TEST(removing_a_slot_frees_it_and_the_next_camera_takes_it);
    RUN_TEST(a_restored_record_keeps_its_slot_and_reaches_the_filter);
    RUN_TEST(priority_is_reordered_and_holds_the_slots);
    RUN_TEST(the_set_takes_new_names_and_a_whole_order);
    RUN_TEST(presence_reads_connection_availability_and_readiness);
    RUN_TEST(a_camera_with_a_lost_bond_is_never_a_candidate);
    RUN_TEST(a_camera_heard_inside_the_window_is_detected_and_stays_so);
    RUN_TEST(a_camera_first_heard_after_the_window_is_not_detected);
    RUN_TEST(a_reading_from_before_the_window_opened_is_not_counted);
    RUN_TEST(the_window_is_open_until_it_has_run_its_length);
    RUN_TEST(a_bound_camera_is_detected_at_once_and_a_removed_one_is_not);
    RUN_TEST(run_connects_the_highest_priority_available_camera);
    RUN_TEST(with_none_detected_nothing_is_selected_until_one_is_heard_in_the_window);
    RUN_TEST(with_none_detected_a_camera_heard_after_the_window_is_never_selected);
    RUN_TEST(selection_waits_for_every_camera_or_t_boot);
    RUN_TEST(selection_prefers_an_awake_camera_and_unknown_ranks_as_awake);
    RUN_TEST(a_camera_heard_after_t_boot_is_not_selected_but_can_be_switched_to);
    RUN_TEST(a_selected_camera_that_fails_to_connect_is_tried_again_not_replaced);
    RUN_TEST(removing_the_active_camera_selects_again_over_what_remains);
    RUN_TEST(a_runtime_loss_reconnects_the_same_camera_and_never_switches);
    RUN_TEST(a_synchronous_connect_failure_still_backs_off);
    RUN_TEST(switch_cycles_the_available_cameras_and_wraps);
    RUN_TEST(switch_skips_a_camera_that_was_never_detected);
    RUN_TEST(switch_steps_onto_a_detected_camera_that_has_gone_silent);
    RUN_TEST(a_press_during_a_connect_abandons_it_and_moves_on);
    RUN_TEST(switch_with_no_other_detected_keeps_the_connection);
    RUN_TEST(switch_connects_an_asleep_camera_that_is_advertising);
    RUN_TEST(hearing_another_camera_while_connected_changes_nothing);
    RUN_TEST(the_backoff_doubles_to_the_ceiling_and_resets_on_success);
    RUN_TEST(only_an_unanswered_dial_is_redialled_and_never_past_the_bound);
    RUN_TEST(no_dial_before_the_supervision_timeout_after_boot);
    RUN_TEST(a_camera_keeps_its_client_and_the_one_used_longest_ago_is_given_up);
    RUN_TEST(a_bond_packs_and_unpacks_through_a_record_and_the_seen_table_answers);
    RUN_TEST(a_camera_of_another_family_is_detected_but_never_a_candidate);
    RUN_TEST(the_driver_refuses_a_record_of_another_family_put_to_it_directly);
    RUN_TEST(an_unservable_camera_higher_in_the_order_never_starves_a_servable_one);
    RUN_TEST(switch_camera_skips_a_camera_the_driver_cannot_serve);
    RUN_TEST(the_registry_holds_one_driver_per_model);
    RUN_TEST(each_camera_is_connected_by_the_driver_its_model_names);
    RUN_TEST(a_switch_across_models_leaves_exactly_one_connection);
    RUN_TEST(the_set_publishes_its_addresses_as_the_scans_filter);
    RUN_TEST(an_unpaired_camera_is_never_recorded_and_never_crowds_out_a_paired_one);
    RUN_TEST(republishing_the_set_keeps_what_was_already_heard_and_forgets_what_left);
    RUN_TEST(the_filter_skips_free_slots_and_holds_no_more_than_the_table);
    RUN_TEST(a_sleeping_nano_outranks_an_awake_gopro_when_readiness_is_unseen);
    RUN_TEST(only_an_eligible_record_of_a_needy_model_raises_the_active_window);
    RUN_TEST(the_active_window_closes_with_the_listening_period);
    RUN_TEST(the_bond_list_answers_from_its_last_reading);
    return UNITY_END();
}
