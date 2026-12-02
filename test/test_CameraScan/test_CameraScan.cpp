// CameraScan: the BLE radio operating policy, the scan record it hands the
// central, and what the advertisements it hears say about the set and to
// discovery.

#include <string.h>

#include <unity.h>

#include "CameraScan.h"
#include "NullDriver.h"

void setUp() {}
void tearDown() {}

namespace
{
// Manufacturer data the stub reads: company 0xCDAB, then the awake bit.
const uint8_t kGoProAwake[] = {0x04, 0xFF, 0xAB, 0xCD, 0x01};
const uint8_t kGoProAsleep[] = {0x04, 0xFF, 0xAB, 0xCD, 0x00};
const uint8_t kStranger[] = {0x04, 0xFF, 0x11, 0x22, 0x01};

struct StubDriver : NullDriver
{
    CameraProtocol protocol() const override { return CameraProtocol::OpenGoPro; }

    AdvertIdentity advertIdentity(const AdvertFacts &f) const override
    {
        return ours(f) ? AdvertIdentity(CameraMaker::GoPro, CameraModel::GoPro) : AdvertIdentity();
    }
    CameraReadiness advertReadiness(const AdvertFacts &f) const override
    {
        if (!ours(f))
        {
            return CameraReadiness::Unknown;
        }
        return f.mfr[2] ? CameraReadiness::Awake : CameraReadiness::Asleep;
    }
    bool holds(const CameraRecord &record) const override
    {
        BleBond b;
        return linked && BleBond::unpack(record, b) && b == held;
    }

    static bool ours(const AdvertFacts &f) { return f.mfrLen == 3 && f.mfr[0] == 0xAB && f.mfr[1] == 0xCD; }

    bool linked = false;
    BleBond held;
};

BleBond bondAt(uint8_t first)
{
    BleBond b;
    b.addr[0] = first;
    b.type = 1;
    return b;
}

CameraRecord recordAt(uint8_t slot, uint8_t first)
{
    CameraRecord r;
    r.slot = slot;
    r.model = CameraModel::GoPro;
    r.bondLen = bondAt(first).pack(r.bond);
    return r;
}

BleAdvert advertFrom(uint8_t first, uint32_t ms, const uint8_t *payload, uint8_t len)
{
    BleAdvert a;
    a.bond = bondAt(first);
    a.ms = ms;
    a.rssi = -60;
    a.len = len;
    memcpy(a.payload, payload, len);
    return a;
}

struct Rig
{
    Rig()
        : scan(drivers)
    {
        drivers.add(driver);
    }

    StubDriver driver;
    CameraDrivers drivers;
    CameraScan scan;
};

void the_policy_is_run_until_setup_and_derived_after_it()
{
    Rig r;
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::Run);
    r.scan.setListeningForReadiness(true);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::RunListen);
    r.scan.enterSetup();
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupNormal);
    r.scan.beginPairing();
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupPairing);
    r.scan.endPairing();
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupNormal);
}

void the_scan_runs_only_with_something_to_hear()
{
    Rig r;
    TEST_ASSERT_FALSE(r.scan.want().runs); // nothing scans before the first pass says so
    r.scan.setNothingToHear(false);
    TEST_ASSERT_TRUE(r.scan.want().runs);
    r.scan.setNothingToHear(true);
    r.scan.setListeningForReadiness(true);
    TEST_ASSERT_TRUE(r.scan.want().runs); // RUN_LISTEN is active, so it runs regardless
    r.scan.enterSetup();
    r.scan.setNothingToHear(false);
    r.scan.beginPairing();
    TEST_ASSERT_FALSE(r.scan.want().runs); // the bind has the radio
}

void the_scan_watches_the_sets_addresses()
{
    Rig r;
    CameraRecord set[3] = {recordAt(1, 0x11), CameraRecord(), recordAt(3, 0x33)};
    r.scan.watch(set, 3);
    const BleScan want = r.scan.want();
    TEST_ASSERT_EQUAL_UINT8(2, want.watched.count());
    TEST_ASSERT_TRUE(want.watched.holds(bondAt(0x11)));
    TEST_ASSERT_TRUE(want.watched.holds(bondAt(0x33)));
    TEST_ASSERT_TRUE(want == r.scan.want());
}

void a_heard_advertisement_dates_a_watched_camera_and_carries_its_readiness()
{
    Rig r;
    CameraRecord set[2] = {recordAt(1, 0x11), recordAt(2, 0x22)};
    r.scan.watch(set, 2);
    r.scan.hear(advertFrom(0x11, 1000, kGoProAsleep, sizeof(kGoProAsleep)));
    r.scan.hear(advertFrom(0x44, 1000, kGoProAwake, sizeof(kGoProAwake))); // not the set's
    TEST_ASSERT_EQUAL_UINT32(500, r.scan.msSinceAdvertised(set[0], 1500));
    TEST_ASSERT_TRUE(r.scan.readiness(set[0]) == CameraReadiness::Asleep);
    TEST_ASSERT_EQUAL_UINT32(SeenTable::kNever, r.scan.msSinceAdvertised(set[1], 1500));
    TEST_ASSERT_TRUE(r.scan.readiness(set[1]) == CameraReadiness::Unknown);

    r.scan.hear(advertFrom(0x11, 1400, kGoProAwake, sizeof(kGoProAwake)));
    TEST_ASSERT_EQUAL_UINT32(100, r.scan.msSinceAdvertised(set[0], 1500));
    TEST_ASSERT_TRUE(r.scan.readiness(set[0]) == CameraReadiness::Awake);
}

void a_record_is_connected_while_a_driver_holds_its_address()
{
    Rig r;
    const CameraRecord rec = recordAt(1, 0x11);
    TEST_ASSERT_FALSE(r.scan.connected(rec));
    r.driver.linked = true;
    r.driver.held = bondAt(0x11);
    TEST_ASSERT_TRUE(r.scan.connected(rec));
    TEST_ASSERT_FALSE(r.scan.connected(recordAt(2, 0x22)));
    TEST_ASSERT_FALSE(r.scan.connected(CameraRecord())); // no bond to read
}

void discovery_is_refused_in_run_and_during_a_bind()
{
    Rig r;
    CameraRecord set[1] = {recordAt(1, 0x11)};
    TEST_ASSERT_FALSE(r.scan.startDiscovery(set, 1, 0));
    r.scan.enterSetup();
    r.scan.beginPairing();
    TEST_ASSERT_FALSE(r.scan.startDiscovery(set, 1, 0));
    r.scan.endPairing();
    TEST_ASSERT_TRUE(r.scan.startDiscovery(set, 1, 0));
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupDiscovery);
    TEST_ASSERT_TRUE(r.scan.want().runs);
    r.scan.closeDiscovery();
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupNormal);
}

void discovery_lists_what_the_scan_hears_until_its_dwell_ends()
{
    Rig r;
    CameraRecord set[1] = {recordAt(1, 0x11)};
    r.scan.enterSetup();
    TEST_ASSERT_TRUE(r.scan.startDiscovery(set, 1, 0));
    r.scan.hear(advertFrom(0x44, 10, kGoProAwake, sizeof(kGoProAwake)));
    r.scan.hear(advertFrom(0x55, 10, kStranger, sizeof(kStranger)));
    r.scan.update(10);
    TEST_ASSERT_EQUAL_UINT8(1, r.scan.discovery().count());
    const DiscoveryCandidate *c = r.scan.discovery().at(0);
    TEST_ASSERT_TRUE(c->bond == bondAt(0x44));
    TEST_ASSERT_TRUE(c->identity.model == CameraModel::GoPro);
    TEST_ASSERT_TRUE(c->awakeKnown && c->awake);

    DiscoveryCandidate picked;
    TEST_ASSERT_TRUE(r.scan.selectCandidate(bondAt(0x44), picked));
    TEST_ASSERT_TRUE(picked.bond == bondAt(0x44));

    TEST_ASSERT_TRUE(r.scan.startDiscovery(set, 1, 100));
    r.scan.update(100 + Discovery::kDwellMs);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupNormal);
}

} // namespace

// While an update holds the session no policy scans, and a
// discovery open when it began is closed; the scan resumes when it ends.
void a_firmware_update_outranks_every_policy_and_scans_nothing()
{
    Rig r;
    CameraRecord set[1] = {recordAt(1, 0x11)};
    r.scan.setNothingToHear(false);
    TEST_ASSERT_TRUE(r.scan.want().runs); // RUN inside the window
    r.scan.setUpdating(true);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupUpdate);
    TEST_ASSERT_FALSE(r.scan.want().runs);
    r.scan.setStatusScan(true);
    TEST_ASSERT_FALSE(r.scan.want().runs);
    r.scan.setUpdating(false);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::StatusScan);
    TEST_ASSERT_TRUE(r.scan.want().runs);

    r.scan.setStatusScan(false);
    r.scan.enterSetup();
    r.scan.setUpdating(true);
    TEST_ASSERT_FALSE(r.scan.startDiscovery(set, 1, 0)); // refused, as under a bind
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupUpdate);
    r.scan.setUpdating(false);
    TEST_ASSERT_TRUE(r.scan.policy() == BlePolicy::SetupNormal);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_policy_is_run_until_setup_and_derived_after_it);
    RUN_TEST(the_scan_runs_only_with_something_to_hear);
    RUN_TEST(the_scan_watches_the_sets_addresses);
    RUN_TEST(a_heard_advertisement_dates_a_watched_camera_and_carries_its_readiness);
    RUN_TEST(a_record_is_connected_while_a_driver_holds_its_address);
    RUN_TEST(discovery_is_refused_in_run_and_during_a_bind);
    RUN_TEST(discovery_lists_what_the_scan_hears_until_its_dwell_ends);
    RUN_TEST(a_firmware_update_outranks_every_policy_and_scans_nothing);
    return UNITY_END();
}
