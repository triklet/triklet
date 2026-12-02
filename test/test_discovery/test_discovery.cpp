// Discovery: the Pair sheet's discovery scan, driven with advertisements the
// bench recorded. The scan's bound and its discovery dwell, the
// session's candidate list and its bound, the rule that nothing is ever
// selected for the user (never the strongest advertiser), completion when the
// dwell elapses or the user selects, and the candidate classifier -- one rule
// per model. Native halves only: discovery on a real radio, and identifying
// candidates by model on one, are not tested here.

#include <string.h>

#include <unity.h>

#include "BleRadio.h"
#include "CameraDrivers.h"
#include "CameraProfile.h"
#include "Discovery.h"
#include "ImageDrivers.h"
#include "TextCopy.h"

void setUp() {}
void tearDown() {}

namespace
{

// The bench GoPro, E6:CC:38:0B:12:79 static random, in the stack's
// little-endian order. Manufacturer data awake (runs A-C of the dwell spike)
// and asleep (run D).
const uint8_t kGoProAddr[6] = {0x79, 0x12, 0x0b, 0x38, 0xcc, 0xe6};
const uint8_t kGoProAwake[] = {0xf2, 0x02, 0x02, 0x01, 0x3e, 0x23, 0x00,
                               0x79, 0x12, 0x0b, 0x38, 0xcc, 0xe6, 0x0c};
const uint8_t kGoProAsleep[] = {0xf2, 0x02, 0x02, 0x00, 0x3e, 0x23, 0x00,
                                0x79, 0x12, 0x0b, 0x38, 0xcc, 0xe6, 0x0c};
const uint16_t kGoProServices[] = {0xFEA6};
const char kGoProName[] = "GoPro 5400";

// The bench Osmo Nano's active-scan response, 88:29:85:A5:B0:BB public, as
// captured.
const uint8_t kNanoAddr[6] = {0xbb, 0xb0, 0xa5, 0x85, 0x29, 0x88};
const uint8_t kNanoMfr[] = {0xaa, 0x08, 0x19, 0x00, 0x00, 0x88, 0x29, 0x85,
                            0xa5, 0xb0, 0xbb, 0x03};
// The same camera awake, with byte 4 at another of the three values it has been
// seen holding. The rule reads neither that byte nor the address that
// follows it, and a fixture differing only in the state byte would not show it.
const uint8_t kNanoMfrAwake[] = {0xaa, 0x08, 0x19, 0x00, 0x40, 0x88, 0x29, 0x85,
                                 0xa5, 0xb0, 0xbb, 0x02};
const uint16_t kNanoServices[] = {0xFFF0, 0x180F, 0x1812};
const char kNanoName[] = "OsmoNano-B0BA";

BleBond bond(const uint8_t *addr, uint8_t type)
{
    BleBond b;
    memcpy(b.addr, addr, 6);
    b.type = type;
    return b;
}

BleBond goproBond()
{
    return bond(kGoProAddr, 1);
}

// Another GoPro, the bench camera's address with its low byte replaced.
BleBond goproNumber(uint8_t n)
{
    BleBond b = goproBond();
    b.addr[0] = n;
    return b;
}

AdvertFacts goproAdvert(const BleBond &b, const uint8_t *mfr, uint8_t mfrLen, int8_t rssi)
{
    AdvertFacts f;
    f.bond = b;
    f.rssi = rssi;
    f.mfr = mfr;
    f.mfrLen = mfrLen;
    f.name = kGoProName;
    f.nameLen = (uint8_t)strlen(kGoProName);
    f.services = kGoProServices;
    f.serviceCount = 1;
    return f;
}

AdvertFacts awakeGoPro(int8_t rssi = -57)
{
    return goproAdvert(goproBond(), kGoProAwake, sizeof kGoProAwake, rssi);
}

// The Nano as an ACTIVE scan delivers it: NimBLE hands the advertisement and
// the scan response as one payload, and everything the rule reads is in the
// response half. Defaults to the recorded asleep field.
AdvertFacts nanoResponse(const uint8_t *mfr = kNanoMfr, uint8_t mfrLen = (uint8_t)sizeof kNanoMfr)
{
    AdvertFacts f;
    f.bond = bond(kNanoAddr, 0);
    f.rssi = -57;
    f.mfr = mfr;
    f.mfrLen = mfrLen;
    f.name = kNanoName;
    f.nameLen = (uint8_t)strlen(kNanoName);
    f.services = kNanoServices;
    f.serviceCount = 3;
    return f;
}

// The same camera under a PASSIVE scan: the local name, and nothing else at all
// (seen so in three probe sessions).
AdvertFacts nanoPassive()
{
    AdvertFacts f;
    f.bond = bond(kNanoAddr, 0);
    f.rssi = -57;
    f.name = kNanoName;
    f.nameLen = (uint8_t)strlen(kNanoName);
    return f;
}

CameraRecord pairedRecord(uint8_t slot, const BleBond &b)
{
    CameraRecord r;
    r.slot = slot;
    r.model = CameraModel::GoPro;
    r.bondLen = b.pack(r.bond);
    return r;
}

// A set with nothing paired.
CameraRecord gEmpty[kCameraSlots];

// The image's two drivers, whose rules read the advertisements.
const ImageDrivers &image()
{
    static const ImageDrivers image;
    return image;
}

const CameraDrivers &drivers()
{
    return image().drivers;
}

} // namespace

// ---- the classifier ----------------------------------------------------------

void a_recorded_gopro_advertisement_is_a_gopro_candidate()
{
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), awakeGoPro(), c));
    TEST_ASSERT_EQUAL(CameraModel::GoPro, c.identity.model);
    TEST_ASSERT_TRUE(c.bond == goproBond());
    TEST_ASSERT_EQUAL_STRING("GoPro 5400", c.name);
    TEST_ASSERT_TRUE(c.awakeKnown);
    TEST_ASSERT_TRUE(c.awake);
    TEST_ASSERT_EQUAL_INT8(-57, c.rssi);
}

void the_asleep_status_byte_reads_asleep()
{
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), goproAdvert(goproBond(), kGoProAsleep, sizeof kGoProAsleep, -60), c));
    TEST_ASSERT_TRUE(c.awakeKnown);
    TEST_ASSERT_FALSE(c.awake);
}

// Selection's readiness on availability's stream: the recorded awake and asleep
// status bytes read as such; no manufacturer data, and a family with no awake
// bit, read Unknown -- never asleep.
void readiness_is_the_status_byte_and_unknown_without_one()
{
    TEST_ASSERT_EQUAL(CameraReadiness::Awake, drivers().advertReadiness(awakeGoPro()));
    TEST_ASSERT_EQUAL(CameraReadiness::Asleep,
                      drivers().advertReadiness(goproAdvert(goproBond(), kGoProAsleep, sizeof kGoProAsleep, -60)));

    AdvertFacts serviceOnly = awakeGoPro();
    serviceOnly.mfr = nullptr;
    serviceOnly.mfrLen = 0;
    TEST_ASSERT_EQUAL(CameraReadiness::Unknown, drivers().advertReadiness(serviceOnly));
    TEST_ASSERT_EQUAL(CameraReadiness::Unknown, drivers().advertReadiness(AdvertFacts()));

    // The Nano's state byte is the LAST of its field, and read only from a
    // field classified as a Nano's. A passive advertisement carries no field
    // at all, so the same camera reads Unknown there.
    TEST_ASSERT_EQUAL(CameraReadiness::Asleep, drivers().advertReadiness(nanoResponse()));
    TEST_ASSERT_EQUAL(CameraReadiness::Awake,
                      drivers().advertReadiness(nanoResponse(kNanoMfrAwake, sizeof kNanoMfrAwake)));
    TEST_ASSERT_EQUAL(CameraReadiness::Unknown, drivers().advertReadiness(nanoPassive()));
}

// Each model's readiness entry: whether its awake bit needs an active scan.
// The rule is about the MODEL, and what makes the assertion worth anything is
// pinning it to what advertReadiness actually does to a PASSIVE advertisement
// of that model: a model said to need no active scan must be readable
// passively, and one said to need it must not be. Asserting the two against
// each other keeps the table honest if either side is ever retuned.
void a_models_readiness_needs_the_scan_that_carries_its_awake_bit()
{
    TEST_ASSERT_FALSE(readinessNeedsActiveScan(CameraModel::GoPro));
    TEST_ASSERT_TRUE(readinessNeedsActiveScan(CameraModel::OsmoNano));
    // A model this image cannot identify is not one an active scan would help.
    TEST_ASSERT_FALSE(readinessNeedsActiveScan(CameraModel::Unknown));

    // The GoPro advertises its status byte outright, so a passive advertisement
    // of one is readable -- which is the claim "needs no active scan".
    TEST_ASSERT_NOT_EQUAL(CameraReadiness::Unknown, drivers().advertReadiness(awakeGoPro()));
    // The Nano's rides in the scan response, so passively it reads Unknown, and
    // selection ranks Unknown as awake. That is the whole reason RUN_LISTEN
    // exists.
    TEST_ASSERT_EQUAL(CameraReadiness::Unknown, drivers().advertReadiness(nanoPassive()));
}

// The RUN_LISTEN radio policy. RUN_LISTEN scans, scans ACTIVELY, and is the
// only policy whose membership filter is the CONTROLLER'S -- every other one
// filters the advertisement stream after the packet is in. The whitelist
// assertions are the ones with teeth: an active scan that did not whitelist
// would scan-request every advertiser in range, broadening RUN scanning to
// unknown devices, which RUN must never do.
void run_listen_is_active_whitelisted_and_alone_in_that()
{
    TEST_ASSERT_TRUE(policyScans(BlePolicy::RunListen));
    TEST_ASSERT_TRUE(policyActive(BlePolicy::RunListen));
    TEST_ASSERT_TRUE(policyWhitelists(BlePolicy::RunListen));

    // Discovery still transmits and still does NOT whitelist: classifying
    // unknown advertisers is the point of it.
    TEST_ASSERT_TRUE(policyActive(BlePolicy::SetupDiscovery));
    TEST_ASSERT_FALSE(policyWhitelists(BlePolicy::SetupDiscovery));

    // RUN outside the listening period, and SETUP_NORMAL, transmit nothing.
    TEST_ASSERT_FALSE(policyActive(BlePolicy::Run));
    TEST_ASSERT_FALSE(policyActive(BlePolicy::SetupNormal));
    TEST_ASSERT_FALSE(policyWhitelists(BlePolicy::Run));
    TEST_ASSERT_FALSE(policyWhitelists(BlePolicy::SetupNormal));
    TEST_ASSERT_FALSE(policyWhitelists(BlePolicy::SetupPairing));
    // An update holds the radio as a bind does.
    TEST_ASSERT_FALSE(policyActive(BlePolicy::SetupUpdate));
    TEST_ASSERT_FALSE(policyWhitelists(BlePolicy::SetupUpdate));

    // An active policy runs whatever the detection window says: the listening
    // period asks for readiness, it does not wait to be told there is a camera.
    TEST_ASSERT_TRUE(scanRuns(BlePolicy::RunListen, false));
    TEST_ASSERT_TRUE(scanRuns(BlePolicy::RunListen, true));
}

// The detection scan is off once there is nothing to hear -- the window
// closed, in RUN and SETUP_NORMAL alike; discovery's dwell runs regardless,
// and a bind suspends scanning either way.
void the_scan_is_off_when_there_is_nothing_to_hear()
{
    TEST_ASSERT_TRUE(scanRuns(BlePolicy::Run, false));
    TEST_ASSERT_FALSE(scanRuns(BlePolicy::Run, true));
    TEST_ASSERT_TRUE(scanRuns(BlePolicy::SetupNormal, false));
    TEST_ASSERT_FALSE(scanRuns(BlePolicy::SetupNormal, true));
    TEST_ASSERT_TRUE(scanRuns(BlePolicy::SetupDiscovery, true));
    TEST_ASSERT_TRUE(scanRuns(BlePolicy::SetupDiscovery, false));
    TEST_ASSERT_FALSE(scanRuns(BlePolicy::SetupPairing, false));
    TEST_ASSERT_FALSE(scanRuns(BlePolicy::SetupPairing, true));
    TEST_ASSERT_FALSE(scanRuns(BlePolicy::SetupUpdate, false));
    TEST_ASSERT_FALSE(scanRuns(BlePolicy::SetupUpdate, true));
}

// The receive duty: RUN receives continuously and SETUP at 30 %, and the
// policy is what chooses. RUN holds no AP; SETUP's duty is the one measured
// holding a Wi-Fi client, and discovery redistributes within it, never above.
void the_receive_window_is_the_policys()
{
    TEST_ASSERT_EQUAL_UINT16(kScanIntervalMs, policyWindowMs(BlePolicy::Run));
    TEST_ASSERT_EQUAL_UINT16(kScanIntervalMs, policyWindowMs(BlePolicy::RunListen));
    TEST_ASSERT_EQUAL_UINT16(30, policyWindowMs(BlePolicy::SetupNormal));
    TEST_ASSERT_EQUAL_UINT16(30, policyWindowMs(BlePolicy::SetupDiscovery));
}

void either_vendor_filter_alone_classifies_a_gopro()
{
    DiscoveryCandidate c;
    AdvertFacts serviceOnly = awakeGoPro();
    serviceOnly.mfr = nullptr;
    serviceOnly.mfrLen = 0;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), serviceOnly, c));
    TEST_ASSERT_FALSE_MESSAGE(c.awakeKnown, "no manufacturer data, so readiness is unknown, not asleep");
    TEST_ASSERT_TRUE_MESSAGE(c.identity.model == CameraModel::Unknown, "no manufacturer data, so no model is named");
    TEST_ASSERT_TRUE(c.identity.maker == CameraMaker::GoPro);

    AdvertFacts companyOnly = awakeGoPro();
    companyOnly.services = nullptr;
    companyOnly.serviceCount = 0;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), companyOnly, c));
    TEST_ASSERT_TRUE(c.awakeKnown);
    TEST_ASSERT_TRUE(c.identity.model == CameraModel::GoPro);
}

// The model is the number the advertisement carries, so a
// MISSION 1 Pro is a MISSION 1 Pro before the bind, and a number this release
// does not list is a GoPro of no listed model, never placed at the HERO12.
void the_advertised_number_names_the_model()
{
    const uint8_t mission[] = {0xf2, 0x02, 0x03, 0x03, 0x45, 0xe3, 0x00};
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), goproAdvert(goproBond(), mission, sizeof mission, -60), c));
    TEST_ASSERT_TRUE(c.identity.model == CameraModel::Mission1Pro);

    uint8_t unlisted[sizeof kGoProAwake];
    memcpy(unlisted, kGoProAwake, sizeof kGoProAwake);
    unlisted[4] = 0x4a;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), goproAdvert(goproBond(), unlisted, sizeof unlisted, -60), c));
    TEST_ASSERT_TRUE(c.identity.model == CameraModel::Unknown);
    TEST_ASSERT_TRUE(c.identity.maker == CameraMaker::GoPro);

    uint8_t schema4[sizeof kGoProAwake];
    memcpy(schema4, kGoProAwake, sizeof kGoProAwake);
    schema4[2] = 0x04;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), goproAdvert(goproBond(), schema4, sizeof schema4, -60), c));
    TEST_ASSERT_TRUE_MESSAGE(c.identity.model == CameraModel::Unknown, "a schema no run has read names no model");
}

// The advertisement and the scan response arrive apart: a row first heard
// without the model takes it when the field that names it arrives.
void a_row_takes_the_model_when_it_is_named()
{
    Discovery d;
    TEST_ASSERT_TRUE(d.start(gEmpty, kCameraSlots, 1000));
    AdvertFacts serviceOnly = awakeGoPro();
    serviceOnly.mfr = nullptr;
    serviceOnly.mfrLen = 0;
    d.offer(drivers(), serviceOnly);
    TEST_ASSERT_TRUE(d.at(0)->identity.model == CameraModel::Unknown);
    d.offer(drivers(), awakeGoPro());
    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    TEST_ASSERT_TRUE(d.at(0)->identity.model == CameraModel::GoPro);
    d.offer(drivers(), serviceOnly);
    TEST_ASSERT_TRUE_MESSAGE(d.at(0)->identity.model == CameraModel::GoPro, "a later field naming none keeps it");
}

// The recorded active-scan response identifies the model, and the state
// byte gives the sheet its readiness.
void a_recorded_nano_scan_response_is_a_nano_candidate()
{
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), nanoResponse(kNanoMfrAwake, sizeof kNanoMfrAwake), c));
    TEST_ASSERT_EQUAL(CameraModel::OsmoNano, c.identity.model);
    TEST_ASSERT_TRUE(c.bond == bond(kNanoAddr, 0));
    TEST_ASSERT_EQUAL_STRING("OsmoNano-B0BA", c.name);
    TEST_ASSERT_TRUE(c.awakeKnown);
    TEST_ASSERT_TRUE(c.awake);

    TEST_ASSERT_TRUE(classifyAdvert(drivers(), nanoResponse(), c));
    TEST_ASSERT_TRUE(c.awakeKnown);
    TEST_ASSERT_FALSE_MESSAGE(c.awake, "the recorded field's last byte is 0x03, asleep");
}

// Both halves are required, and each is tested by removing the other. A GoPro
// needs only one of its two, so this is the rule's real difference.
void a_nano_needs_the_model_byte_and_the_service_together()
{
    DiscoveryCandidate c;

    AdvertFacts noService = nanoResponse();
    noService.services = nullptr;
    noService.serviceCount = 0;
    TEST_ASSERT_FALSE_MESSAGE(classifyAdvert(drivers(), noService, c), "0x19 without 0xFFF0 is not offered");

    AdvertFacts noMfr = nanoResponse();
    noMfr.mfr = nullptr;
    noMfr.mfrLen = 0;
    TEST_ASSERT_FALSE_MESSAGE(classifyAdvert(drivers(), noMfr, c), "0xFFF0 without 0x19 is not offered");

    // A DJI company id carrying another model byte is another camera, and this
    // release does not claim it.
    uint8_t other[sizeof kNanoMfr];
    memcpy(other, kNanoMfr, sizeof kNanoMfr);
    other[2] = 0x1a;
    TEST_ASSERT_FALSE(classifyAdvert(drivers(), nanoResponse(other, sizeof other), c));
}

// Another DJI camera is named by its model byte and offered as not yet
// supported, with or without the service: the Action 4's byte in the Action 6's
// recorded scan response. It reads no Nano state byte.
void another_dji_camera_is_named_and_not_supported()
{
    const uint8_t action4[] = {0xaa, 0x08, 0x14, 0x00, 0xfa, 0x88, 0x29, 0x85, 0xdc, 0x30, 0xd2, 0x00};
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), nanoResponse(action4, sizeof action4), c));
    TEST_ASSERT_TRUE(c.identity.model == CameraModel::OsmoAction4);
    TEST_ASSERT_FALSE(c.awakeKnown);

    AdvertFacts noService = nanoResponse(action4, sizeof action4);
    noService.services = nullptr;
    noService.serviceCount = 0;
    TEST_ASSERT_TRUE_MESSAGE(classifyAdvert(drivers(), noService, c), "naming needs no service");
    TEST_ASSERT_TRUE(c.identity.model == CameraModel::OsmoAction4);
}

// The Action 6's scan response as the 2026-10-25 probe read it is an Action 6
// candidate: its byte and the service together, as the Nano's rule reads, and
// no awake bit (heard is awake).
void a_recorded_action6_scan_response_is_an_action6_candidate()
{
    const uint8_t action6[] = {0xaa, 0x08, 0x18, 0x00, 0xfa, 0x88, 0x29, 0x85, 0xdc, 0x30, 0xd2, 0x00};
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), nanoResponse(action6, sizeof action6), c));
    TEST_ASSERT_TRUE(c.identity.model == CameraModel::OsmoAction6);
    TEST_ASSERT_FALSE(c.awakeKnown);
    TEST_ASSERT_EQUAL(CameraReadiness::Unknown, drivers().advertReadiness(nanoResponse(action6, sizeof action6)));

    AdvertFacts noService = nanoResponse(action6, sizeof action6);
    noService.services = nullptr;
    noService.serviceCount = 0;
    TEST_ASSERT_FALSE_MESSAGE(classifyAdvert(drivers(), noService, c), "0xFFF0 is half the rule");
}

// The rule is not satisfiable by a passive scan, which is why the
// discovery policy scans actively. The name is a display field and never an
// identity, so the one thing a passive scan does carry classifies nothing.
void a_passively_heard_nano_is_not_a_candidate()
{
    DiscoveryCandidate c;
    TEST_ASSERT_FALSE(classifyAdvert(drivers(), nanoPassive(), c));
}

// The two rules are disjoint: every recorded advertisement is placed by one
// driver or by neither, so what classifies it does not depend on the order the
// drivers were added in.
void no_recorded_advertisement_is_placed_by_both_drivers()
{
    struct Row
    {
        AdvertFacts f;
        CameraModel gopro; // what GoProDriver places it as
        CameraModel nano;  // what NanoDriver places it as
    };
    const Row rows[] = {
        {awakeGoPro(), CameraModel::GoPro, CameraModel::Unknown},
        {goproAdvert(goproBond(), kGoProAsleep, sizeof kGoProAsleep, -60), CameraModel::GoPro, CameraModel::Unknown},
        {nanoResponse(), CameraModel::Unknown, CameraModel::OsmoNano},
        {nanoResponse(kNanoMfrAwake, sizeof kNanoMfrAwake), CameraModel::Unknown, CameraModel::OsmoNano},
        {nanoPassive(), CameraModel::Unknown, CameraModel::Unknown}};
    for (const Row &r : rows)
    {
        const AdvertIdentity g = image().gopro.advertIdentity(r.f);
        const AdvertIdentity n = image().nano.advertIdentity(r.f);
        TEST_ASSERT_EQUAL(r.gopro, g.model);
        TEST_ASSERT_EQUAL(r.nano, n.model);
        TEST_ASSERT_EQUAL(r.gopro != CameraModel::Unknown, g.recognised());
        TEST_ASSERT_EQUAL(r.nano != CameraModel::Unknown, n.recognised());
        // A driver that does not place an advertisement reads no state from it.
        if (r.gopro == CameraModel::Unknown)
        {
            TEST_ASSERT_EQUAL(CameraReadiness::Unknown, image().gopro.advertReadiness(r.f));
        }
        if (r.nano == CameraModel::Unknown)
        {
            TEST_ASSERT_EQUAL(CameraReadiness::Unknown, image().nano.advertReadiness(r.f));
        }
    }
}

void an_unclassifiable_advertiser_is_not_a_candidate()
{
    AdvertFacts f;
    f.bond = bond(kNanoAddr, 1);
    DiscoveryCandidate c;
    TEST_ASSERT_FALSE(classifyAdvert(drivers(), f, c));
}

void a_long_name_is_truncated_to_the_row()
{
    const char kLong[] = "GoPro with a name much longer than twenty";
    AdvertFacts f = awakeGoPro();
    f.name = kLong;
    f.nameLen = (uint8_t)strlen(kLong);
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), f, c));
    TEST_ASSERT_EQUAL_UINT32(kCameraNameChars, strlen(c.name));
}

// The cut is in bytes, and a character that straddles it goes whole: the row
// keeps nineteen bytes rather than a lead byte the page would draw as U+FFFD.
// Passed unterminated, as an advertisement's name is.
void a_long_name_is_not_cut_inside_a_character()
{
    const char kLong[] = "GoPro de Jos\xc3\xa9 Mart\xc3\xadnez"; // i-acute at bytes 19-20
    AdvertFacts f = awakeGoPro();
    f.name = kLong;
    f.nameLen = (uint8_t)(sizeof kLong - 1);
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), f, c));
    TEST_ASSERT_EQUAL_STRING("GoPro de Jos\xc3\xa9 Mart", c.name);

    // A clean boundary keeps all twenty; seven three-byte characters keep six.
    TEST_ASSERT_EQUAL_UINT8(20, utf8Fit("GoPro de Jos\xc3\xa9 Martin", 21, 20));
    TEST_ASSERT_EQUAL_UINT8(18, utf8Fit("\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac"
                                        "\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac",
                                        21, 20));
}

// ---- the payload reader -----------------------------------------------------
// Payloads assembled from the recorded fields above, in the AD layout the
// stack delivers: advertisement first, scan response appended.

void a_gopro_payload_reads_into_a_candidate()
{
    const uint8_t payload[] = {
        0x02, 0x01, 0x06,       // flags
        0x03, 0x02, 0xa6, 0xfe, // incomplete 16-bit uuids: 0xFEA6
        0x0f, 0xff, 0xf2, 0x02, 0x02, 0x01, 0x3e, 0x23, 0x00,
        0x79, 0x12, 0x0b, 0x38, 0xcc, 0xe6, 0x0c,                     // manufacturer data, awake
        0x0b, 0x09, 'G', 'o', 'P', 'r', 'o', ' ', '5', '4', '0', '0', // scan response: name
    };
    AdvertFacts f;
    uint16_t services[4];
    readAdvertPayload(payload, sizeof payload, f, services, 4);
    TEST_ASSERT_EQUAL_UINT8(1, f.serviceCount);
    TEST_ASSERT_EQUAL_HEX16(0xFEA6, f.services[0]);
    TEST_ASSERT_EQUAL_UINT8(sizeof kGoProAwake, f.mfrLen);
    TEST_ASSERT_EQUAL_MEMORY(kGoProAwake, f.mfr, sizeof kGoProAwake);
    TEST_ASSERT_EQUAL_UINT8(10, f.nameLen);

    f.bond = goproBond();
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), f, c));
    TEST_ASSERT_EQUAL_STRING("GoPro 5400", c.name);
    TEST_ASSERT_TRUE(c.awake);
}

void a_nano_payload_reads_into_a_candidate()
{
    const uint8_t payload[] = {
        0x0e, 0x09, 'O', 's', 'm', 'o', 'N', 'a', 'n', 'o', '-', 'B', '0', 'B', 'A',
        0x07, 0x03, 0xf0, 0xff, 0x0f, 0x18, 0x12, 0x18, // scan response: three uuids
        0x0d, 0xff, 0xaa, 0x08, 0x19, 0x00, 0x00, 0x88, 0x29, 0x85, 0xa5, 0xb0, 0xbb, 0x03};
    AdvertFacts f;
    uint16_t services[4];
    readAdvertPayload(payload, sizeof payload, f, services, 4);
    TEST_ASSERT_EQUAL_UINT8(3, f.serviceCount);
    TEST_ASSERT_EQUAL_HEX16(0x1812, f.services[2]);
    TEST_ASSERT_EQUAL_UINT8(13, f.nameLen);
    TEST_ASSERT_EQUAL_MEMORY(kNanoMfr, f.mfr, sizeof kNanoMfr);

    f.bond = bond(kNanoAddr, 0);
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(classifyAdvert(drivers(), f, c));
    TEST_ASSERT_EQUAL(CameraModel::OsmoNano, c.identity.model);
    TEST_ASSERT_EQUAL_STRING("OsmoNano-B0BA", c.name);
    TEST_ASSERT_FALSE(c.awake);
}

void a_malformed_structure_ends_the_walk_and_keeps_what_came_before()
{
    const uint8_t payload[] = {
        0x03, 0x02, 0xa6, 0xfe,
        0x09, 0xff, 0xf2, 0x02, // claims eight data bytes, carries two
    };
    AdvertFacts f;
    uint16_t services[4];
    readAdvertPayload(payload, sizeof payload, f, services, 4);
    TEST_ASSERT_EQUAL_UINT8(1, f.serviceCount);
    TEST_ASSERT_NULL(f.mfr);

    const uint8_t zero[] = {0x00, 0x03, 0x02, 0xa6, 0xfe};
    AdvertFacts g;
    readAdvertPayload(zero, sizeof zero, g, services, 4);
    TEST_ASSERT_EQUAL_UINT8(0, g.serviceCount);
}

void service_uuids_past_the_buffer_are_not_written()
{
    const uint8_t payload[] = {0x09, 0x03, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0xa6, 0xfe};
    AdvertFacts f;
    uint16_t services[3] = {0, 0, 0};
    readAdvertPayload(payload, sizeof payload, f, services, 2);
    TEST_ASSERT_EQUAL_UINT8(2, f.serviceCount);
    TEST_ASSERT_EQUAL_HEX16(0, services[2]);
}

// ---- the machine ------------------------------------------------------------

void nothing_is_listed_before_the_sheet_opens()
{
    Discovery d;
    d.offer(drivers(), awakeGoPro());
    TEST_ASSERT_EQUAL(DiscoveryState::Idle, d.state());
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
}

void opening_the_sheet_scans_and_lists_a_camera_as_it_appears()
{
    Discovery d;
    TEST_ASSERT_TRUE(d.start(gEmpty, kCameraSlots, 1000));
    TEST_ASSERT_TRUE(d.scanning());
    d.offer(drivers(), awakeGoPro());
    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    TEST_ASSERT_EQUAL_STRING("GoPro 5400", d.at(0)->name);
    TEST_ASSERT_NULL(d.at(1));
}

void a_full_set_refuses_the_scan_before_it_starts()
{
    CameraRecord full[kCameraSlots];
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        full[i] = pairedRecord((uint8_t)(i + 1), goproNumber((uint8_t)(0xA0 + i)));
    }
    Discovery d;
    TEST_ASSERT_FALSE_MESSAGE(d.start(full, kCameraSlots, 0), "SET_FULL is refused before a scan starts");
    TEST_ASSERT_EQUAL(DiscoveryState::Idle, d.state());
}

void an_already_paired_camera_is_not_offered()
{
    CameraRecord set[kCameraSlots];
    set[0] = pairedRecord(1, goproBond());
    Discovery d;
    TEST_ASSERT_TRUE(d.start(set, kCameraSlots, 0));
    d.offer(drivers(), awakeGoPro());
    d.offer(drivers(), goproAdvert(goproNumber(0x01), kGoProAwake, sizeof kGoProAwake, -70));
    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    TEST_ASSERT_TRUE(d.at(0)->bond == goproNumber(0x01));
}

void a_camera_heard_again_is_refreshed_not_repeated()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0);
    d.offer(drivers(), awakeGoPro(-57));
    d.offer(drivers(), goproAdvert(goproBond(), kGoProAsleep, sizeof kGoProAsleep, -63));
    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    TEST_ASSERT_FALSE(d.at(0)->awake);
    TEST_ASSERT_EQUAL_INT8(-63, d.at(0)->rssi);
}

void a_later_packet_keeps_what_an_earlier_one_told()
{
    // An active scan hears the advertisement and its response apart: one
    // without a name or manufacturer data must not blank the row.
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0);
    d.offer(drivers(), awakeGoPro());
    AdvertFacts bare = awakeGoPro(-80);
    bare.name = nullptr;
    bare.nameLen = 0;
    bare.mfr = nullptr;
    bare.mfrLen = 0;
    d.offer(drivers(), bare);
    TEST_ASSERT_EQUAL_STRING("GoPro 5400", d.at(0)->name);
    TEST_ASSERT_TRUE(d.at(0)->awakeKnown);
    TEST_ASSERT_TRUE(d.at(0)->awake);
    TEST_ASSERT_EQUAL_INT8(-80, d.at(0)->rssi);
}

void the_list_holds_eight_and_says_when_it_found_more()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0);
    for (uint8_t i = 0; i < Discovery::kCandidates; i++)
    {
        d.offer(drivers(), goproAdvert(goproNumber(i), kGoProAwake, sizeof kGoProAwake, -60));
    }
    TEST_ASSERT_FALSE(d.truncated());
    d.offer(drivers(), goproAdvert(goproNumber(0x40), kGoProAwake, sizeof kGoProAwake, -30));
    TEST_ASSERT_EQUAL_UINT8(Discovery::kCandidates, d.count());
    TEST_ASSERT_TRUE_MESSAGE(d.truncated(), "a ninth camera is a truncation notice");
    // A listed camera heard again is not a ninth.
    Discovery e;
    e.start(gEmpty, kCameraSlots, 0);
    for (uint8_t i = 0; i < Discovery::kCandidates; i++)
    {
        e.offer(drivers(), goproAdvert(goproNumber(i), kGoProAwake, sizeof kGoProAwake, -60));
    }
    e.offer(drivers(), goproAdvert(goproNumber(3), kGoProAwake, sizeof kGoProAwake, -50));
    TEST_ASSERT_FALSE(e.truncated());
}

void the_scan_completes_on_the_dwell_and_never_on_the_first_hit()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 5000);
    d.offer(drivers(), awakeGoPro());
    d.update(7000);
    TEST_ASSERT_TRUE_MESSAGE(d.scanning(), "a candidate at 2 s does not end the scan");
    d.update(5000 + Discovery::kDwellMs - 1);
    TEST_ASSERT_TRUE(d.scanning());
    TEST_ASSERT_EQUAL_UINT32(Discovery::kDwellMs - 1, d.elapsedMs(5000 + Discovery::kDwellMs - 1));
    d.update(5000 + Discovery::kDwellMs);
    TEST_ASSERT_EQUAL_MESSAGE(DiscoveryState::Complete, d.state(),
                              "the dwell is the bound, and completion wins at equality");
    TEST_ASSERT_EQUAL_UINT32(Discovery::kDwellMs, d.elapsedMs(5000 + Discovery::kDwellMs + 900));
    TEST_ASSERT_FALSE(d.noCameras());
}

void the_dwell_survives_the_clock_wrapping()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0xFFFFF000u);
    d.update(0x00000100u);
    TEST_ASSERT_TRUE(d.scanning());
    d.update(0xFFFFF000u + Discovery::kDwellMs);
    TEST_ASSERT_EQUAL(DiscoveryState::Complete, d.state());
}

void a_scan_that_found_nothing_is_no_cameras()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0);
    d.offer(drivers(), nanoPassive()); // heard, and identified as nothing
    TEST_ASSERT_FALSE_MESSAGE(d.noCameras(), "not before completion");
    d.update(Discovery::kDwellMs);
    TEST_ASSERT_TRUE(d.noCameras());
}

void nothing_is_listed_once_the_scan_is_over()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0);
    d.update(Discovery::kDwellMs);
    d.offer(drivers(), awakeGoPro());
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
}

void a_lone_candidate_at_completion_is_still_not_selected()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0);
    d.offer(drivers(), awakeGoPro());
    d.update(Discovery::kDwellMs);
    TEST_ASSERT_EQUAL_MESSAGE(DiscoveryState::Complete, d.state(), "the user always selects");
    TEST_ASSERT_EQUAL_UINT8(1, d.count());
}

void selecting_while_scanning_ends_the_scan_with_the_candidate()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0);
    d.offer(drivers(), awakeGoPro());
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(d.select(goproBond(), c));
    TEST_ASSERT_TRUE(c.bond == goproBond());
    TEST_ASSERT_EQUAL(CameraModel::GoPro, c.identity.model);
    TEST_ASSERT_EQUAL(DiscoveryState::Idle, d.state());
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
}

void selecting_after_completion_is_accepted()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0);
    d.offer(drivers(), awakeGoPro());
    d.update(Discovery::kDwellMs);
    DiscoveryCandidate c;
    TEST_ASSERT_TRUE(d.select(goproBond(), c));
    TEST_ASSERT_EQUAL(DiscoveryState::Idle, d.state());
}

void a_selection_not_in_this_scans_list_is_refused()
{
    Discovery d;
    DiscoveryCandidate c;
    TEST_ASSERT_FALSE_MESSAGE(d.select(goproBond(), c), "no scan, no list");
    d.start(gEmpty, kCameraSlots, 0);
    d.offer(drivers(), awakeGoPro());
    TEST_ASSERT_FALSE(d.select(goproNumber(0x01), c));
    TEST_ASSERT_TRUE(d.scanning());
    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    // A camera from an earlier scan, listed then, is not in this one's list.
    d.close();
    d.start(gEmpty, kCameraSlots, 100);
    TEST_ASSERT_FALSE(d.select(goproBond(), c));
}

void closing_the_sheet_discards_the_list()
{
    Discovery d;
    d.start(gEmpty, kCameraSlots, 0);
    d.offer(drivers(), awakeGoPro());
    for (uint8_t i = 0; i < Discovery::kCandidates; i++)
    {
        d.offer(drivers(), goproAdvert(goproNumber(i), kGoProAwake, sizeof kGoProAwake, -60));
    }
    d.close();
    TEST_ASSERT_EQUAL(DiscoveryState::Idle, d.state());
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
    TEST_ASSERT_FALSE(d.truncated());
    TEST_ASSERT_EQUAL_UINT32(0, d.elapsedMs(5000));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_recorded_gopro_advertisement_is_a_gopro_candidate);
    RUN_TEST(the_asleep_status_byte_reads_asleep);
    RUN_TEST(readiness_is_the_status_byte_and_unknown_without_one);
    RUN_TEST(the_scan_is_off_when_there_is_nothing_to_hear);
    RUN_TEST(the_receive_window_is_the_policys);
    RUN_TEST(either_vendor_filter_alone_classifies_a_gopro);
    RUN_TEST(the_advertised_number_names_the_model);
    RUN_TEST(a_row_takes_the_model_when_it_is_named);
    RUN_TEST(another_dji_camera_is_named_and_not_supported);
    RUN_TEST(a_recorded_action6_scan_response_is_an_action6_candidate);
    RUN_TEST(a_recorded_nano_scan_response_is_a_nano_candidate);
    RUN_TEST(a_nano_needs_the_model_byte_and_the_service_together);
    RUN_TEST(a_passively_heard_nano_is_not_a_candidate);
    RUN_TEST(no_recorded_advertisement_is_placed_by_both_drivers);
    RUN_TEST(an_unclassifiable_advertiser_is_not_a_candidate);
    RUN_TEST(a_long_name_is_truncated_to_the_row);
    RUN_TEST(a_long_name_is_not_cut_inside_a_character);
    RUN_TEST(a_gopro_payload_reads_into_a_candidate);
    RUN_TEST(a_nano_payload_reads_into_a_candidate);
    RUN_TEST(a_malformed_structure_ends_the_walk_and_keeps_what_came_before);
    RUN_TEST(service_uuids_past_the_buffer_are_not_written);
    RUN_TEST(nothing_is_listed_before_the_sheet_opens);
    RUN_TEST(opening_the_sheet_scans_and_lists_a_camera_as_it_appears);
    RUN_TEST(a_full_set_refuses_the_scan_before_it_starts);
    RUN_TEST(an_already_paired_camera_is_not_offered);
    RUN_TEST(a_camera_heard_again_is_refreshed_not_repeated);
    RUN_TEST(a_later_packet_keeps_what_an_earlier_one_told);
    RUN_TEST(the_list_holds_eight_and_says_when_it_found_more);
    RUN_TEST(the_scan_completes_on_the_dwell_and_never_on_the_first_hit);
    RUN_TEST(the_dwell_survives_the_clock_wrapping);
    RUN_TEST(a_scan_that_found_nothing_is_no_cameras);
    RUN_TEST(nothing_is_listed_once_the_scan_is_over);
    RUN_TEST(a_lone_candidate_at_completion_is_still_not_selected);
    RUN_TEST(selecting_while_scanning_ends_the_scan_with_the_candidate);
    RUN_TEST(selecting_after_completion_is_accepted);
    RUN_TEST(a_selection_not_in_this_scans_list_is_refused);
    RUN_TEST(closing_the_sheet_discards_the_list);
    RUN_TEST(a_models_readiness_needs_the_scan_that_carries_its_awake_bit);
    RUN_TEST(run_listen_is_active_whitelisted_and_alone_in_that);
    return UNITY_END();
}
