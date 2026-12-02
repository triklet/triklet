// The Setup server's pure half: the one snapshot and its JSON, the header
// summary, the gatherer, the Controls form, Save Changes applied through the
// shipped runtime, and the Cameras tab. Everything here runs with no server, no Wi-Fi
// and no device; a pass says the shapes are right and the documents agree,
// never that a phone can read them.

#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "CameraBond.h"
#include "CameraScan.h"
#include "CamerasForm.h"
#include "ChannelIdentify.h"
#include "ConfigDefaults.h"
#include "ControlsForm.h"
#include "ControlSet.h"
#include "GoProDriver.h"
#include "JsonOut.h"
#include "MemoryBlobStore.h"
#include "ScriptedKeyStore.h"
#include "SetupRequest.h"
#include "SetupSnapshot.h"
#include "SnapshotGather.h"
#include "SnapshotJson.h"
#include "StoreSeed.h"

void setUp()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
}
void tearDown() {}

namespace
{

bool has(const char *doc, const char *fragment)
{
    return strstr(doc, fragment) != nullptr;
}

// Balanced and terminated: the writer's own invariants, checked from outside.
bool balanced(const char *doc)
{
    int depth = 0;
    bool inStr = false;
    bool escaped = false;
    for (const char *p = doc; *p; p++)
    {
        if (inStr)
        {
            if (escaped)
                escaped = false;
            else if (*p == '\\')
                escaped = true;
            else if (*p == '"')
                inStr = false;
            continue;
        }
        if (*p == '"')
            inStr = true;
        else if (*p == '{' || *p == '[')
            depth++;
        else if (*p == '}' || *p == ']')
            depth--;
        if (depth < 0)
            return false;
    }
    return depth == 0 && !inStr;
}

// A bridge in Setup on its first boot: supported FC, RC current, both
// documents Reset, the button's entry record.
SetupSnapshot firstBoot()
{
    SetupSnapshot s;
    s.uptimeMs = 12345;
    s.mode = BridgeMode::Setup;
    s.fc = FcState::Supported;
    s.variant = FcVariant::Inav;
    s.version = FcVersion{8, 0, 1};
    s.floors = kStandaloneFcFloors;
    s.apiMajor = 2;
    s.apiMinor = 5;
    s.osdCapable = true;
    s.haveSample = true;
    s.sample.count = 8;
    for (uint8_t i = 0; i < 8; i++)
        s.sample.values[i] = (uint16_t)(1000 + i * 100);
    s.sample.valid = true;
    s.sampleAgeMs = 90;
    s.rcCurrent = true;
    s.haveEntry = true;
    s.entry.authority = SetupAuthority::LocalButton;
    s.entry.reading = EntryReading::Disarmed;
    s.entry.capturedMs = 2100;
    s.bridge = ConfigDefaults::make(PairSet()).bridge;
    s.fcBaud = 115200;
    strcpy(s.osd.status, "FRNT REC 01:05");
    s.apUp = true;
    strcpy(s.ip, "10.0.0.1");
    strcpy(s.apSsid, "triklet");
    s.target = "BETAFPV SuperD";
    s.firmware = "0.6.0 (bd53db5)";
    s.conditions.raise(Condition::ConfigReset, CapabilityState::Failed);
    s.conditions.raise(Condition::PairingLost, CapabilityState::Failed);
    return s;
}

} // namespace

// ---- the header summary ---------------------------

static void the_header_ranks_fc_problem_over_warnings_over_the_plain_word()
{
    Diagnostics d;
    TEST_ASSERT_EQUAL(HeaderSummary::Setup, headerSummaryFor(d));

    d.raise(Condition::ConfigReset, CapabilityState::Failed);
    TEST_ASSERT_EQUAL(HeaderSummary::CheckWarnings, headerSummaryFor(d));

    d.raise(Condition::FcNeverDetected, CapabilityState::Failed);
    TEST_ASSERT_EQUAL(HeaderSummary::FcProblem, headerSummaryFor(d));

    // A disabled OSD is not attention, and not a warning in the header.
    Diagnostics e;
    e.raise(Condition::OsdUnavailable, CapabilityState::Disabled);
    TEST_ASSERT_EQUAL(HeaderSummary::Setup, headerSummaryFor(e));

    // A camera's availability is not the bridge's health. The header reads
    // the attention summary, so an offline camera is its card's to show and
    // not the header's -- the same reading an unsupported model gets.
    e.raise(Condition::ActiveCameraOffline, CapabilityState::Failed, 1);
    e.raise(Condition::NoCameraDetectable, CapabilityState::Failed);
    TEST_ASSERT_EQUAL(HeaderSummary::Setup, headerSummaryFor(e));
}

// ---- JsonOut ---------------------------------------------------------------

static void json_out_escapes_and_separates()
{
    char buf[128];
    JsonOut j(buf, sizeof buf);
    j.beginObject();
    j.key("a");
    j.str("q\"b\\s\n");
    j.key("n");
    j.integer(-42);
    j.key("l");
    j.beginArray();
    j.boolean(true);
    j.null();
    j.integer(7);
    j.unsignedInteger(4294967295u);
    j.endArray();
    j.endObject();
    TEST_ASSERT_TRUE(j.ok());
    TEST_ASSERT_EQUAL_STRING("{\"a\":\"q\\\"b\\\\s\\u000a\",\"n\":-42,\"l\":[true,null,7,4294967295]}", buf);
    TEST_ASSERT_EQUAL_UINT16(strlen(buf), j.length());
}

static void json_out_refuses_a_document_that_does_not_fit()
{
    char buf[8];
    JsonOut j(buf, sizeof buf);
    j.beginObject();
    j.key("abc");
    j.str("def");
    j.endObject();
    TEST_ASSERT_FALSE(j.ok());
    TEST_ASSERT_TRUE(strlen(buf) < sizeof buf); // terminated where it stopped
}

// A clock is written like any integer and left out of the digest, so the sender
// can tell a document whose clocks alone moved from one that changed.
static uint32_t ageAndValue(char *buf, uint16_t cap, uint32_t age, long v)
{
    JsonOut j(buf, cap);
    j.beginObject();
    j.key("ageMs");
    j.clock(age);
    j.key("v");
    j.integer(v);
    j.endObject();
    return j.digest();
}

static void json_out_digest_skips_clocks_only()
{
    char buf[64];
    const uint32_t young = ageAndValue(buf, sizeof buf, 5, 7);
    const uint32_t old = ageAndValue(buf, sizeof buf, 123456, 7);
    TEST_ASSERT_EQUAL_STRING("{\"ageMs\":123456,\"v\":7}", buf);
    TEST_ASSERT_EQUAL_HEX32(young, old);                              // the clock alone moved
    TEST_ASSERT_NOT_EQUAL(young, ageAndValue(buf, sizeof buf, 5, 8)); // a value moved
}

// A camera held and reporting every field the Active Camera card shows.
CameraTruth reportingTruth(uint32_t now, uint32_t big)
{
    CameraTruth t;
    t.observeLink(1, CameraLinkState::Connected, now);
    const CameraTelemetry::Field fields[] = {
        CameraTelemetry::Field::Recording,
        CameraTelemetry::Field::RecordingSeconds,
        CameraTelemetry::Field::BatteryPercent,
        CameraTelemetry::Field::RemainingVideoSeconds,
        CameraTelemetry::Field::RemainingPhotos,
        CameraTelemetry::Field::Mode,
    };
    for (CameraTelemetry::Field f : fields)
    {
        CameraTelemetry m;
        m.field = f;
        m.value = f == CameraTelemetry::Field::Recording        ? 1
                  : f == CameraTelemetry::Field::BatteryPercent ? 100
                  : f == CameraTelemetry::Field::Mode           ? (uint32_t)CameraMode::Video
                                                                : big;
        t.apply(m, now);
    }
    t.update(now);
    return t;
}

// ---- the snapshot's JSON -----------------------------------------------------

static void a_first_boot_snapshot_serialises_every_card()
{
    char buf[kSnapshotJsonBytes];
    const uint16_t n = writeSnapshotJson(firstBoot(), buf, sizeof buf);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_TRUE(balanced(buf));

    TEST_ASSERT_TRUE(has(buf, "\"mode\":\"Setup\""));
    TEST_ASSERT_TRUE(has(buf, "\"header\":\"CheckWarnings\""));
    TEST_ASSERT_TRUE(has(buf, "\"fc\":{\"state\":\"Supported\",\"variant\":\"INAV\",\"version\":\"8.0.1\",\"minVersion\":\"8.0.0\",\"api\":\"2.5\",\"osdCapable\":true,\"baud\":115200}"));
    TEST_ASSERT_TRUE(has(buf, "\"rc\":{\"current\":true,\"ageMs\":90,\"values\":[1000,1100,1200,1300,1400,1500,1600,1700]}"));
    TEST_ASSERT_TRUE(has(buf, "\"entry\":{\"authority\":\"LocalButton\",\"reading\":\"Disarmed\",\"capturedMs\":2100}"));
    // The defaults are three Triggers on aux 0, Unassigned.
    TEST_ASSERT_TRUE(has(buf, "\"record\":{\"kind\":\"Trigger\",\"aux\":0,"));
    TEST_ASSERT_TRUE(has(buf, "\"network\":{\"ssid\":\"triklet\",\"raised\":\"triklet\",\"ip\":\"10.0.0.1\",\"apUp\":true}"));
    // The two strings as the composer made them, the flight view in
    // Setup too.
    TEST_ASSERT_TRUE(has(buf, "\"osd\":{\"status\":\"FRNT REC 01:05\",\"media\":\"\"}"));
    TEST_ASSERT_FALSE(has(buf, "\"osdFlight\""));
    TEST_ASSERT_FALSE(has(buf, "\"liveTest\""));
    // On by default, and nothing waiting for a restart.
    TEST_ASSERT_TRUE(has(buf, "\"cameraFunction\":{\"on\":true,\"atBoot\":true}"));
    TEST_ASSERT_TRUE(has(buf, "\"target\":\"BETAFPV SuperD\",\"firmware\":\"0.6.0 (bd53db5)\""));
    TEST_ASSERT_TRUE(has(buf, "\"cameras\":{\"paired\":0,\"bonds\":0,\"active\":null,\"list\":[]}"));
    TEST_ASSERT_TRUE(has(buf, "{\"c\":\"ConfigReset\",\"state\":\"Failed\",\"detail\":0,\"guidance\":\"SetTheControlsUpAgain\"}"));
    char row[96];
    snprintf(row, sizeof row, "{\"c\":\"PairingLost\",\"state\":\"Failed\",\"detail\":0,\"guidance\":\"%s\"}",
             guidanceName(Diagnostics::guidanceFor(Condition::PairingLost)));
    TEST_ASSERT_TRUE(has(buf, row));
}

// The card's fields as the camera reported them.
static void the_active_camera_serialises_what_the_camera_reported()
{
    SetupSnapshot s = firstBoot();
    s.haveActive = true;
    s.active.slot = 1;
    s.active.model = CameraModel::GoPro;
    strcpy(s.active.cameraName, "GoPro 1");
    strcpy(s.active.osdName, "CAM1");
    s.activePriority = 1;
    s.truth = reportingTruth(5000, 3600);
    s.activeLink = CameraLinkState::Connected;

    char buf[kSnapshotJsonBytes];
    const uint16_t n = writeSnapshotJson(s, buf, sizeof buf);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_TRUE(has(buf, "\"active\":{\"slot\":1,\"priority\":1,\"name\":\"GoPro 1\",\"osdName\":\"CAM1\","
                              "\"model\":\"GoPro HERO12 Black\",\"support\":\"Expected\",\"state\":\"Rec\",\"offline\":false,"
                              "\"link\":\"Connected\",\"mode\":\"Video\",\"battery\":100,\"capacity\":60,"
                              "\"unit\":\"Minutes\",\"recordingS\":3600}"));

    // A figure the camera has not reported is null, never a zero.
    s.truth = CameraTruth();
    s.truth.observeLink(1, CameraLinkState::Connecting, 5000);
    s.activeLink = CameraLinkState::Connecting;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"state\":\"Connecting\",\"offline\":true,\"link\":\"Connecting\",\"mode\":null,"
                              "\"battery\":null,\"capacity\":null,\"unit\":null,\"recordingS\":null}"));
}

// The active camera's card and its offline presentation, in a case seen on
// the bench. The bridge HOLDS the camera and the camera has reported nothing,
// so the OSD's collapse says OFFLINE while the link says Connected -- and
// without the link field the page could not tell that from a camera that had
// gone. The two fields must therefore be able to disagree within one
// document.
static void a_held_camera_that_has_reported_nothing_is_offline_and_connected()
{
    SetupSnapshot s = firstBoot();
    s.haveActive = true;
    s.active.slot = 1;
    // Connected, with no telemetry applied: the truth's "held, but it has said
    // nothing yet", which derive() reports as Connecting.
    s.truth.observeLink(true, CameraLinkState::Connected, 5000);
    s.activeLink = CameraLinkState::Connected;

    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"state\":\"Connecting\",\"offline\":true,\"link\":\"Connected\","));

    // And the case it was being confused with: nothing held at all.
    s.truth.observeLink(true, CameraLinkState::Idle, 5000);
    s.activeLink = CameraLinkState::Idle;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"state\":\"CamLost\",\"offline\":true,\"link\":\"Idle\","));
}

// The list in priority order, each row with its tier and presence;
// presence is null while availability is not current.
static void the_camera_list_serialises_in_priority_order_with_presence()
{
    SetupSnapshot s = firstBoot();
    s.cameraRowCount = 2;
    s.cameraRows[0].slot = 2;
    s.cameraRows[0].model = CameraModel::GoPro;
    strcpy(s.cameraRows[0].cameraName, "Chest");
    strcpy(s.cameraRows[0].osdName, "CHST");
    s.cameraPresence[0] = CameraPresence::DetectedAsleep;
    s.cameraRows[1].slot = 1;
    s.cameraRows[1].model = CameraModel::OsmoNano;
    strcpy(s.cameraRows[1].cameraName, "Front");
    strcpy(s.cameraRows[1].osdName, "FRNT");
    s.cameraPresence[1] = CameraPresence::Connected;

    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"list\":[{\"slot\":2,\"name\":\"Chest\",\"osdName\":\"CHST\",\"model\":\"GoPro HERO12 Black\","
                              "\"support\":\"Expected\",\"lacks\":0,\"presence\":\"DetectedAsleep\"},"
                              "{\"slot\":1,\"name\":\"Front\",\"osdName\":\"FRNT\",\"model\":\"DJI Osmo Nano\","
                              "\"support\":\"Expected\",\"lacks\":0,\"presence\":\"Connected\"}]"));

    s.presenceCurrent = false;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"support\":\"Expected\",\"lacks\":0,\"presence\":null},"));
}

// A GoPro candidate as the scan lists it.
static DiscoveryCandidate goproCandidate(uint8_t addrByte, const char *name)
{
    DiscoveryCandidate c;
    c.bond.addr[0] = addrByte;
    for (uint8_t i = 1; i < 6; i++)
        c.bond.addr[i] = (uint8_t)(0x10 * i);
    c.bond.type = 1;
    c.identity.model = CameraModel::GoPro;
    strncpy(c.name, name, kCameraNameChars);
    c.rssi = -61;
    return c;
}

// The sheet's scan, its rows with their compatibility tier, and the bind.
static void the_pair_sheet_serialises_the_scan_and_the_bind()
{
    SetupSnapshot s = firstBoot();
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"pair\":{\"scan\":\"Idle\",\"elapsedMs\":0,\"dwellMs\":30000,"
                              "\"truncated\":false,\"candidates\":[],"
                              "\"outcome\":\"None\",\"slot\":0,\"released\":0,"
                              "\"approving\":false}"));

    s.scan = DiscoveryState::Scanning;
    s.scanElapsedMs = 4200;
    s.candidateCount = 1;
    s.candidates[0] = goproCandidate(0x79, "GoPro 1234");
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"scan\":\"Scanning\",\"elapsedMs\":4200,"));
    TEST_ASSERT_TRUE(has(buf, "\"candidates\":[{\"id\":\"791020304050-1\",\"model\":\"GoPro HERO12 Black\","
                              "\"name\":\"GoPro 1234\",\"rssi\":-61,\"awake\":null,"
                              "\"support\":\"Expected\"}]"));

    // An advertisement naming no listed model is the maker's camera, unsupported.
    s.candidates[0].identity = AdvertIdentity(CameraMaker::GoPro, CameraModel::Unknown);
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"model\":\"GoPro\",\"name\":\"GoPro 1234\""));
    TEST_ASSERT_TRUE(has(buf, "\"support\":\"Unsupported\"}]"));
    s.candidates[0].identity = AdvertIdentity(CameraMaker::Dji, CameraModel::OsmoAction5Pro);
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"model\":\"DJI Osmo Action 5 Pro\",\"name\":\"GoPro 1234\""));
    TEST_ASSERT_TRUE(has(buf, "\"support\":\"Unsupported\"}]"));
    s.candidates[0].identity = AdvertIdentity(CameraMaker::Dji, CameraModel::OsmoAction6);
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"model\":\"DJI Osmo Action 6\",\"name\":\"GoPro 1234\""));
    TEST_ASSERT_TRUE(has(buf, "\"support\":\"Expected\"}]"));

    s.scan = DiscoveryState::Idle;
    s.candidateCount = 0;
    s.pairOutcome = PairingOutcome::Paired;
    s.pairedSlot = 1;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"outcome\":\"Paired\",\"slot\":1,\"released\":0,\"approving\":false}"));

    // While a bind runs with a camera held, the sheet names the one released.
    s.substate = SetupSubstate::Pairing;
    s.pairOutcome = PairingOutcome::None;
    s.pairedSlot = 0;
    s.releasedSlot = 3;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"outcome\":\"None\",\"slot\":0,\"released\":3,\"approving\":false}"));

    // And while that bind waits for the camera's owner to approve, it
    // says so -- the sheet must not show a wait on a person as a stall.
    s.awaitingApproval = true;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"released\":3,\"approving\":true}"));
}

// The page's handle on a candidate: the bond's bytes in the stack's order and
// its type, and nothing that is not exactly that shape.
static void a_bond_id_round_trips_and_refuses_anything_else()
{
    const DiscoveryCandidate c = goproCandidate(0xE6, "");
    char id[kBondIdChars + 1];
    writeBondId(c.bond, id);
    TEST_ASSERT_EQUAL_STRING("e61020304050-1", id);

    BleBond b;
    TEST_ASSERT_TRUE(parseBondId(id, b));
    TEST_ASSERT_TRUE(b == c.bond);
    TEST_ASSERT_TRUE(parseBondId("E61020304050-1", b));
    TEST_ASSERT_TRUE(b == c.bond);

    TEST_ASSERT_FALSE(parseBondId(nullptr, b));
    TEST_ASSERT_FALSE(parseBondId("", b));
    TEST_ASSERT_FALSE(parseBondId("e61020304050-", b));
    TEST_ASSERT_FALSE(parseBondId("e61020304050-12", b));
    TEST_ASSERT_FALSE(parseBondId("e61020304050_1", b));
    TEST_ASSERT_FALSE(parseBondId("g61020304050-1", b));
    TEST_ASSERT_FALSE(parseBondId("e61020304050-4", b));
}

// A refusal says why and nothing else.
static void a_refusal_is_named()
{
    SetupReply rep;
    rep.refusal = SetupRefusal::NotInList;
    TEST_ASSERT_FALSE(rep.ok());
    char buf[96];
    TEST_ASSERT_TRUE(writeReplyJson(rep, buf, sizeof buf) > 0);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false,\"refused\":\"NotInList\"}", buf);

    // The Pair sheet in a boot that found the camera function off.
    rep.refusal = SetupRefusal::CameraFunctionOff;
    TEST_ASSERT_TRUE(writeReplyJson(rep, buf, sizeof buf) > 0);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false,\"refused\":\"CameraFunctionOff\"}", buf);
}

static void no_entry_and_no_sample_are_null_and_empty_not_absent()
{
    SetupSnapshot s;
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"entry\":null"));
    TEST_ASSERT_TRUE(has(buf, "\"rc\":{\"current\":false,\"ageMs\":0,\"values\":[]}"));
    TEST_ASSERT_TRUE(has(buf, "\"header\":\"Setup\""));
    TEST_ASSERT_TRUE(has(buf, "\"conditions\":[]"));
}

// Identify Channel through the snapshot. The sheet is absent as null, exactly
// as the entry and the active camera are: a page that reads a missing key as
// "no operation" and one that reads null as one must agree.
static void no_identify_operation_is_null_not_absent()
{
    SetupSnapshot s;
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"identify\":null"));
}

// An open operation names the card that asked, where it has got to, and the two
// bounds the page draws against -- so the 15 s and the 3.0 s on the page are the
// firmware's figures and not a second copy.
static void an_open_identify_names_its_action_state_and_both_bounds()
{
    SetupSnapshot s = firstBoot();
    s.identifyAction = ControlAction::Mode;
    s.identifyState = ChannelIdentify::State::Identified;
    s.identifyAux = 7;
    s.identifyElapsedMs = 2400;

    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(balanced(buf));
    TEST_ASSERT_TRUE(has(buf, "\"identify\":{\"action\":\"mode\",\"state\":\"Identified\""));
    TEST_ASSERT_TRUE(has(buf, "\"rejection\":\"None\",\"aux\":7,\"moved\":[],\"elapsedMs\":2400"));
    TEST_ASSERT_TRUE(has(buf, "\"timeoutMs\":15000"));
    TEST_ASSERT_TRUE(has(buf, "\"leaseMs\":3000"));
}

// The two rejections tell the user to do different things and are
// never collapsed into one failure. They reach the page as different words, and
// neither is inferred from the elapsed time.
static void the_two_identify_rejections_reach_the_page_apart()
{
    SetupSnapshot s = firstBoot();
    s.identifyState = ChannelIdentify::State::Rejected;
    char buf[kSnapshotJsonBytes];

    s.identifyRejection = ChannelIdentify::Rejection::Ambiguous;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"state\":\"Rejected\""));
    TEST_ASSERT_TRUE(has(buf, "\"rejection\":\"Ambiguous\""));

    // Ambiguous names what moved, as AUX numbers, so the user can pick one.
    s.identifyMoved = (1u << 1) | (1u << 5);
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"moved\":[2,6]"));
    s.identifyMoved = 0;

    s.identifyRejection = ChannelIdentify::Rejection::NoMovement;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"rejection\":\"NoMovement\""));
}

// The form the server decodes an Identify start from. An unknown name is
// refused rather than defaulted, so a stale page cannot start an operation on a
// card the user is not looking at.
static void the_identify_action_decodes_by_name_and_refuses_the_rest()
{
    ControlAction a = ControlAction::SwitchCamera;
    TEST_ASSERT_TRUE(parseControlAction("record", a));
    TEST_ASSERT_TRUE(a == ControlAction::Record);
    TEST_ASSERT_TRUE(parseControlAction("mode", a));
    TEST_ASSERT_TRUE(a == ControlAction::Mode);
    TEST_ASSERT_TRUE(parseControlAction("switchCamera", a));
    TEST_ASSERT_TRUE(a == ControlAction::SwitchCamera);

    ControlAction untouched = ControlAction::Mode;
    TEST_ASSERT_FALSE(parseControlAction("Record", untouched));
    TEST_ASSERT_FALSE(parseControlAction("", untouched));
    TEST_ASSERT_FALSE(parseControlAction(nullptr, untouched));
    TEST_ASSERT_FALSE(parseControlAction("Photo", untouched));
    TEST_ASSERT_TRUE(untouched == ControlAction::Mode);
}

// kSnapshotJsonBytes is a contract: the largest snapshot this image can
// produce fits it, so no state of the bridge is one the page cannot see.
static void a_maximal_snapshot_fits_the_bound()
{
    SetupSnapshot s = firstBoot();
    s.sample.count = ControlSample::kMaxChannels;
    for (uint8_t i = 0; i < ControlSample::kMaxChannels; i++)
        s.sample.values[i] = 2115;
    memset(s.bridge.setupSsid, 'W', kSetupSsidChars);
    s.bridge.setupSsid[kSetupSsidChars] = 0;
    s.fcBaud = 0xFFFFFFFFu;
    s.uptimeMs = 4294967295u;
    s.sampleAgeMs = 4294967295u;
    memset(s.osd.status, 'W', kOsdElementChars);
    memset(s.osd.media, 'W', kOsdElementChars);
    strcpy(s.ip, "255.255.255.255");
    memset(s.apSsid, 'W', kSetupSsidChars);
    s.apSsid[kSetupSsidChars] = 0;
    s.target = "a display name as long as the target model allows it to be";
    s.firmware = "255.255.255 (0123456+)";
    // The longest update the transaction can hold: a warning whose candidate
    // is all characters the writer must escape. A failure's reason is shorter.
    s.update.state = UpdateState::Warning;
    memset(s.update.candidate, '"', TargetScan::kNameChars);
    s.haveActive = true;
    s.active.slot = 8;
    memset(s.active.cameraName, 'N', kCameraNameChars);
    memset(s.active.osdName, 'O', kCameraOsdNameChars);
    s.active.model = CameraModel::OsmoNano;
    s.activePriority = 8;
    s.truth = reportingTruth(5000, 4294967295u);
    s.scan = DiscoveryState::Complete;
    s.scanElapsedMs = 4294967295u;
    s.scanTruncated = true;
    s.candidateCount = Discovery::kCandidates;
    for (uint8_t i = 0; i < Discovery::kCandidates; i++)
    {
        s.candidates[i] = goproCandidate(i, "\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"");
        s.candidates[i].rssi = -128;
        s.candidates[i].awakeKnown = true;
        // the longest name a candidate is shown by
        s.candidates[i].identity = AdvertIdentity(CameraMaker::Dji, CameraModel::OsmoAction5Pro);
    }
    s.pairOutcome = PairingOutcome::BindTimeout;
    s.pairedSlot = 8;
    s.releasedSlot = 8;
    // The longest Identify sheet that is also REACHABLE: a rejection is only
    // ever carried with Rejected, and Ambiguous with every channel named is
    // longer than NoMovement, which names none. Padding it with a combination
    // the machine cannot produce would buy headroom against a document that
    // cannot exist.
    s.identifyAction = ControlAction::SwitchCamera;
    s.identifyState = ChannelIdentify::State::Rejected;
    s.identifyRejection = ChannelIdentify::Rejection::Ambiguous;
    s.identifyMoved = ((uint32_t)1 << ChannelIdentify::kMaxAux) - 1;
    s.identifyElapsedMs = 4294967295u;
    // Every monitor row live and as long as one can be: an edge clear of BOTH
    // axis limits, so all four thresholds are numbers rather than the shorter
    // null an open side sends, and the longest event a control can produce.
    for (uint8_t a = 0; a < kControlActions; a++)
    {
        ControlMonitor &m = s.controls[a];
        m.live = true;
        m.reading.thresholds = RangeEvaluator::thresholdsOf(Range{901, 2099});
        m.reading.active = true;
        m.reading.baselined = true;
        m.event = ControlEvent(ControlEventKind::Region, CameraMode::Photo);
        m.eventAgeMs = 4294967295u;
    }

    s.cameraRowCount = kCameraSlots;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        CameraRecord &r = s.cameraRows[i];
        r.slot = (uint8_t)(i + 1);
        r.model = CameraModel::OsmoNano;
        memset(r.cameraName, '"', kCameraNameChars);
        memset(r.osdName, 'O', kCameraOsdNameChars);
        s.cameraPresence[i] = CameraPresence::DetectedAsleep;
    }
    s.conditions.clear();
    for (uint8_t c = 0; c < kConditionCount; c++)
    {
        const Condition cond = (Condition)c;
        if (cond == Condition::CameraModelUnsupported || cond == Condition::PairingIntegrity)
        {
            for (uint8_t slot = 1; slot <= kCameraSlots; slot++)
            {
                s.conditions.raise(cond, CapabilityState::Failed, slot);
            }
        }
        else
        {
            s.conditions.raise(cond, CapabilityState::Unsupported, 255);
        }
    }
    TEST_ASSERT_EQUAL_UINT8(Diagnostics::kMaxActive, s.conditions.count());

    char buf[kSnapshotJsonBytes];
    const uint16_t n = writeSnapshotJson(s, buf, sizeof buf);
    TEST_ASSERT_TRUE_MESSAGE(n > 0, "the maximal snapshot did not fit kSnapshotJsonBytes");
    TEST_ASSERT_TRUE(balanced(buf));
    TEST_ASSERT_TRUE_MESSAGE(n < kSnapshotJsonBytes - 256, "less than 256 bytes of headroom");
}

// A product leaves whole sections out. Each omitted key is absent, never null,
// and every key kept is written exactly as in the whole document.
static void a_section_left_out_is_absent_and_the_rest_unchanged()
{
    const uint16_t without = SnapshotSection::Fc | SnapshotSection::Rc | SnapshotSection::Entry |
                             SnapshotSection::Identify | SnapshotSection::Monitor |
                             SnapshotSection::FcSupported | SnapshotSection::Osd | SnapshotSection::Network |
                             SnapshotSection::Update;
    const SetupSnapshot s = firstBoot();
    char whole[kSnapshotJsonBytes];
    char part[kSnapshotJsonBytes];
    uint32_t wholeDigest = 0;
    uint32_t partDigest = 0;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, whole, sizeof whole, &wholeDigest) > 0);
    char all[kSnapshotJsonBytes];
    TEST_ASSERT_EQUAL_UINT16(strlen(whole), writeSnapshotJson(s, all, sizeof all, nullptr, SnapshotSection::All));
    TEST_ASSERT_EQUAL_STRING(whole, all);

    TEST_ASSERT_TRUE(writeSnapshotJson(s, part, sizeof part, &partDigest, SnapshotSection::All & ~without) > 0);
    TEST_ASSERT_TRUE(balanced(part));
    const char *gone[] = {"\"fc\":", "\"rc\":", "\"entry\":", "\"identify\":", "\"monitor\":",
                          "\"fcSupported\":", "\"osd\":", "\"network\":", "\"update\":"};
    for (const char *key : gone)
    {
        TEST_ASSERT_TRUE_MESSAGE(has(whole, key), key);
        TEST_ASSERT_FALSE_MESSAGE(has(part, key), key);
    }
    TEST_ASSERT_TRUE(has(part, "{\"uptimeMs\":"));
    const char *kept[] = {"\"controls\":{", "\"osdSend\":", "\"cameraFunction\":{", "\"lazyStart\":{",
                          "\"target\":", "\"cameras\":{", "\"pair\":{", "\"conditions\":["};
    for (const char *key : kept)
    {
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(part, key), key);
    }
    // Everything from the cameras on follows the last section left out.
    const char *wc = strstr(whole, "\"cameras\":{");
    const char *pc = strstr(part, "\"cameras\":{");
    TEST_ASSERT_EQUAL_STRING(wc, pc);
    TEST_ASSERT_TRUE(wholeDigest != partDigest);
}

// The session's one instance, read through the gatherer: the elapsed time on
// the page is the machine's own (the acquisition clock, measured from start),
// not a figure the page or the gatherer keeps in parallel.
static void the_gatherer_reads_the_open_identify_operation()
{
    SnapshotGatherer g;
    SnapshotSources src;
    const ConfigDocument doc = ConfigDefaults::make(PairSet());
    const PairSet pairs;
    const Diagnostics none;

    ChannelIdentify ci;
    ci.start(9000);
    src.identify = &ci;
    src.identifyAction = ControlAction::SwitchCamera;
    src.now = 11500;

    const SetupSnapshot &s = g.gather(src, doc, pairs, none);
    TEST_ASSERT_TRUE(s.identifyState == ChannelIdentify::State::Baselining);
    TEST_ASSERT_TRUE(s.identifyAction == ControlAction::SwitchCamera);
    TEST_ASSERT_TRUE(s.identifyRejection == ChannelIdentify::Rejection::None);
    TEST_ASSERT_EQUAL_UINT32(2500, s.identifyElapsedMs);
    TEST_ASSERT_EQUAL_UINT8(0, s.identifyAux);
    TEST_ASSERT_EQUAL_UINT32(0, s.identifyMoved);
}

// ---- the gatherer ------------------------------------------------------------

// The one gatherer the product and the harness share: a sample noted between
// gathers is kept with its age, and nothing else carries over.
static void the_gatherer_keeps_the_last_sample_and_its_age()
{
    SnapshotGatherer g;
    SnapshotSources src;
    const ConfigDocument doc = ConfigDefaults::make(PairSet());
    const PairSet pairs;
    const Diagnostics none;

    src.now = 500;
    const SetupSnapshot &s0 = g.gather(src, doc, pairs, none);
    TEST_ASSERT_FALSE(s0.haveSample);
    TEST_ASSERT_EQUAL_UINT32(0, s0.sampleAgeMs);

    ControlSample sample;
    sample.count = 4;
    sample.values[2] = 1700;
    sample.valid = true;
    g.noteSample(sample, 1000);

    src.now = 1300;
    const SetupSnapshot &s1 = g.gather(src, doc, pairs, none);
    TEST_ASSERT_TRUE(s1.haveSample);
    TEST_ASSERT_EQUAL_UINT32(300, s1.sampleAgeMs);
    TEST_ASSERT_EQUAL_UINT16(1700, s1.sample.values[2]);

    // No sample since: the same values, older.
    src.now = 1900;
    const SetupSnapshot &s2 = g.gather(src, doc, pairs, none);
    TEST_ASSERT_TRUE(s2.haveSample);
    TEST_ASSERT_EQUAL_UINT32(900, s2.sampleAgeMs);
    TEST_ASSERT_EQUAL_UINT16(1700, s2.sample.values[2]);
}

static void the_gatherer_copies_its_sources_and_counts_the_paired_set()
{
    SnapshotGatherer g;
    SnapshotSources src;
    src.now = 4000;
    src.mode = BridgeMode::Setup;
    src.link.state = FcState::Supported;
    src.link.variant = FcVariant::Inav;
    src.link.version = FcVersion{8, 0, 1};
    src.link.apiMajor = 2;
    src.link.apiMinor = 5;
    src.link.osdCapable = true;
    src.link.rcCurrent = true;
    EntryRecord entry;
    entry.capturedMs = 2100;
    entry.authority = SetupAuthority::LocalButton;
    entry.reading = EntryReading::Disarmed;
    src.entry = &entry;
    src.apIp = "10.0.0.1";
    src.apSsid = "triklet";
    src.target = "BETAFPV SuperD";
    src.firmware = "0.6.0 (bd53db5)";
    UpdateStatus failed;
    failed.state = UpdateState::Failed;
    strcpy(failed.reason, "Wrong Magic Byte");
    src.update = &failed;
    src.bonds = 3;

    PairSet pairs;
    pairs.records[0].slot = 1;
    pairs.records[2].slot = 3;
    ConfigDocument doc = ConfigDefaults::make(pairs);
    doc.bridge.record.aux = 5;
    Diagnostics set;
    set.raise(Condition::ConfigReset, CapabilityState::Failed);

    const SetupSnapshot &s = g.gather(src, doc, pairs, set);
    TEST_ASSERT_EQUAL_UINT32(4000, s.uptimeMs);
    TEST_ASSERT_TRUE(s.mode == BridgeMode::Setup);
    TEST_ASSERT_TRUE(s.fc == FcState::Supported);
    TEST_ASSERT_TRUE(s.variant == FcVariant::Inav);
    TEST_ASSERT_EQUAL_UINT8(1, s.version.patch);
    TEST_ASSERT_EQUAL_UINT8(5, s.apiMinor);
    TEST_ASSERT_TRUE(s.osdCapable);
    TEST_ASSERT_TRUE(s.rcCurrent);
    TEST_ASSERT_TRUE(s.haveEntry);
    TEST_ASSERT_EQUAL_UINT32(2100, s.entry.capturedMs);
    TEST_ASSERT_EQUAL_UINT8(5, s.bridge.record.aux);
    TEST_ASSERT_EQUAL_UINT8(2, s.pairedCount);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(3, s.bondCount, "the key store's count is its own, not the paired count");
    TEST_ASSERT_TRUE(s.apUp);
    TEST_ASSERT_EQUAL_STRING("10.0.0.1", s.ip);
    TEST_ASSERT_EQUAL_STRING("BETAFPV SuperD", s.target);
    TEST_ASSERT_EQUAL_STRING("0.6.0 (bd53db5)", s.firmware);
    TEST_ASSERT_EQUAL(UpdateState::Failed, s.update.state);
    TEST_ASSERT_EQUAL_STRING("Wrong Magic Byte", s.update.reason);
    TEST_ASSERT_EQUAL_UINT8(1, s.conditions.count());
    // No operation has ever been started, so the sheet is Idle rather than a
    // state nobody produced. The SITL harness gathers with this pointer null.
    TEST_ASSERT_TRUE(s.identifyState == ChannelIdentify::State::Idle);
    TEST_ASSERT_EQUAL_UINT32(0, s.identifyElapsedMs);
    TEST_ASSERT_FALSE(s.haveActive);

    // The set in priority order, each row with its presence; the list follows
    // the set, not the pair document.
    GoProDriver gopro;
    CameraDrivers drivers;
    drivers.add(gopro);
    CameraScan camScan(drivers);
    // Restored as the boot restores them, so detection is the window's and not
    // a bind's: slot 3 alone is heard inside it.
    CameraSet camSet(camScan, 30000);
    const char *osd[3] = {"AAAA", "BBBB", "CCCC"};
    for (uint8_t i = 0; i < 3; i++)
    {
        CameraRecord rec;
        rec.slot = (uint8_t)(i + 1);
        rec.model = CameraModel::GoPro;
        rec.bondLen = kCameraBondBytes;
        for (uint8_t j = 0; j < kCameraBondBytes; j++)
            rec.bond[j] = (uint8_t)(0x10 * (i + 1) + j);
        strcpy(rec.osdName, osd[i]);
        TEST_ASSERT_EQUAL_UINT8(i + 1, camSet.restore(rec));
    }
    camSet.observe(0);
    // Slot 3 advertises awake: the bench GoPro's recorded manufacturer data,
    // AD-framed.
    BleAdvert heard = {};
    TEST_ASSERT_TRUE(BleBond::unpack(*camSet.bySlot(3), heard.bond));
    heard.ms = 100;
    const uint8_t awake[] = {15, 0xFF, 0xf2, 0x02, 0x02, 0x01, 0x3e, 0x23, 0x00,
                             0x79, 0x12, 0x0b, 0x38, 0xcc, 0xe6, 0x0c};
    memcpy(heard.payload, awake, sizeof awake);
    heard.len = sizeof awake;
    camScan.hear(heard);
    camSet.observe(200);
    camSet.raisePriority(2);
    src.set = &camSet;
    src.availabilityCurrent = false;
    const SetupSnapshot &l = g.gather(src, doc, pairs, set);
    TEST_ASSERT_EQUAL_UINT8(3, l.cameraRowCount);
    TEST_ASSERT_EQUAL_UINT8(3, l.cameraRows[1].slot);
    TEST_ASSERT_EQUAL_STRING("CCCC", l.cameraRows[1].osdName);
    TEST_ASSERT_TRUE(l.cameraPresence[1] == CameraPresence::DetectedAwake);
    TEST_ASSERT_TRUE(l.cameraPresence[0] == CameraPresence::NotDetected);
    TEST_ASSERT_FALSE(l.presenceCurrent);
    src.set = nullptr;
    src.availabilityCurrent = true;
    TEST_ASSERT_EQUAL_UINT8(0, g.gather(src, doc, pairs, set).cameraRowCount);

    // The latched value travels beside the document's own.
    TEST_ASSERT_TRUE(g.gather(src, doc, pairs, set).cameraFunctionAtBoot);
    src.cameraFunctionAtBoot = false;
    TEST_ASSERT_FALSE(g.gather(src, doc, pairs, set).cameraFunctionAtBoot);

    // A held camera and its truth, copied whole.
    CameraRecord held;
    held.slot = 3;
    held.bondLen = 7;
    strcpy(held.cameraName, "Chest");
    const CameraTruth truth = reportingTruth(4000, 600);
    src.active = &held;
    src.activePriority = 2;
    src.truth = &truth;
    const SetupSnapshot &u = g.gather(src, doc, pairs, set);
    TEST_ASSERT_TRUE(u.haveActive);
    TEST_ASSERT_EQUAL_STRING("Chest", u.active.cameraName);
    TEST_ASSERT_EQUAL_UINT8(2, u.activePriority);
    TEST_ASSERT_TRUE(u.truth.state() == CameraTruthState::Rec);
    src.active = nullptr;
    src.truth = nullptr;

    // The scan's list is copied row by row; a closed scan leaves no rows.
    Discovery scan;
    TEST_ASSERT_TRUE(scan.start(nullptr, 0, 3000));
    scan.offer(goproCandidate(0x21, "GoPro A"));
    scan.offer(goproCandidate(0x22, "GoPro B"));
    src.discovery = &scan;
    const SetupSnapshot &v = g.gather(src, doc, pairs, set);
    TEST_ASSERT_TRUE(v.scan == DiscoveryState::Scanning);
    TEST_ASSERT_EQUAL_UINT32(1000, v.scanElapsedMs);
    TEST_ASSERT_EQUAL_UINT8(2, v.candidateCount);
    TEST_ASSERT_EQUAL_STRING("GoPro B", v.candidates[1].name);
    scan.close();
    const SetupSnapshot &w = g.gather(src, doc, pairs, set);
    TEST_ASSERT_EQUAL_UINT8(0, w.candidateCount);
    TEST_ASSERT_EQUAL_STRING("", w.candidates[0].name);
    src.discovery = nullptr;

    // The absences are absences, not what the last gather said.
    src.entry = nullptr;
    src.apIp = nullptr;
    const SetupSnapshot &t = g.gather(src, doc, pairs, set);
    TEST_ASSERT_FALSE(t.haveEntry);
    TEST_ASSERT_FALSE(t.haveActive);
    TEST_ASSERT_FALSE(t.apUp);
    TEST_ASSERT_EQUAL_STRING("", t.ip);
}

// ---- the Controls form -----------------------------------------------------

// Every key of the tab, as the page posts them.
void postWhole(ControlsForm &f, const ControlsFields &c)
{
    char v[16];
    static const char *const kActions[] = {"record.", "mode.", "switchCamera."};
    const ControlConfig *ctl[] = {&c.record, &c.mode, &c.switchCamera};
    snprintf(v, sizeof v, "%u", (unsigned)c.enabledModes);
    TEST_ASSERT_TRUE(f.set("modes", v));
    for (int a = 0; a < 3; a++)
    {
        char key[32];
        snprintf(key, sizeof key, "%skind", kActions[a]);
        TEST_ASSERT_TRUE(f.set(key, controlKindName(ctl[a]->kind)));
        snprintf(key, sizeof key, "%saux", kActions[a]);
        snprintf(v, sizeof v, "%u", (unsigned)ctl[a]->aux);
        TEST_ASSERT_TRUE(f.set(key, v));
        snprintf(key, sizeof key, "%smin", kActions[a]);
        snprintf(v, sizeof v, "%u", (unsigned)ctl[a]->range.min);
        TEST_ASSERT_TRUE(f.set(key, v));
        snprintf(key, sizeof key, "%smax", kActions[a]);
        snprintf(v, sizeof v, "%u", (unsigned)ctl[a]->range.max);
        TEST_ASSERT_TRUE(f.set(key, v));
        snprintf(key, sizeof key, "%sboundary", kActions[a]);
        snprintf(v, sizeof v, "%u", (unsigned)ctl[a]->boundaryUs);
        TEST_ASSERT_TRUE(f.set(key, v));
        snprintf(key, sizeof key, "%sboundary2", kActions[a]);
        snprintf(v, sizeof v, "%u", (unsigned)ctl[a]->boundary2Us);
        TEST_ASSERT_TRUE(f.set(key, v));
        snprintf(key, sizeof key, "%scycleLow", kActions[a]);
        TEST_ASSERT_TRUE(f.set(key, ctl[a]->cycleLow ? "true" : "false"));
    }
}

static void the_form_decodes_the_tabs_fields_and_refuses_the_rest()
{
    ControlsForm f;
    TEST_ASSERT_FALSE(f.complete());

    TEST_ASSERT_TRUE(f.set("record.kind", "Trigger"));
    TEST_ASSERT_TRUE(f.set("record.aux", "2"));
    TEST_ASSERT_TRUE(f.set("record.min", "1600"));
    TEST_ASSERT_TRUE(f.set("record.max", "2100"));
    TEST_ASSERT_TRUE(f.set("mode.kind", "Selector"));
    TEST_ASSERT_TRUE(f.set("mode.boundary", "1500"));
    TEST_ASSERT_TRUE(f.set("mode.cycleLow", "false"));
    TEST_ASSERT_TRUE(f.set("mode.boundary2", "1750"));
    TEST_ASSERT_TRUE(f.set("modes", "7"));

    TEST_ASSERT_FALSE(f.set("record.aux", "19")); // beyond kMaxChannels
    TEST_ASSERT_FALSE(f.set("record.min", "16x0"));
    TEST_ASSERT_FALSE(f.set("record.kind", "Button"));
    TEST_ASSERT_FALSE(f.set("switchCamera.colour", "red"));
    TEST_ASSERT_FALSE(f.set("setupSsid", "x")); // the Config tab's, not this form's
    TEST_ASSERT_FALSE(f.set("record.aux", ""));

    const ControlsFields &c = f.fields();
    TEST_ASSERT_EQUAL(ControlKind::Trigger, c.record.kind);
    TEST_ASSERT_EQUAL_UINT8(2, c.record.aux);
    TEST_ASSERT_EQUAL_UINT16(1600, c.record.range.min);
    TEST_ASSERT_EQUAL_UINT16(2100, c.record.range.max);
    TEST_ASSERT_EQUAL(ControlKind::Selector, c.mode.kind);
    TEST_ASSERT_EQUAL_UINT16(1500, c.mode.boundaryUs);
    TEST_ASSERT_FALSE(c.mode.cycleLow);
    TEST_ASSERT_EQUAL_UINT16(1750, c.mode.boundary2Us);
    TEST_ASSERT_EQUAL_UINT16(7, c.enabledModes); // Video, Photo and Burst

    // A partial form is not a form: the server refuses it rather than filling
    // the rest from a document another task owns.
    TEST_ASSERT_FALSE(f.complete());
    ControlsForm whole;
    postWhole(whole, ControlsFields::of(ConfigDefaults::make(PairSet()).bridge));
    TEST_ASSERT_TRUE(whole.complete());
}

// ---- Save Changes through the runtime ---------------------------

static void save_controls_commits_the_tabs_fields_and_nothing_else()
{
    ConfigRuntime rt;
    rt.begin();

    SetupRequest r;
    r.kind = SetupRequest::Kind::SaveControls;
    r.controls = ControlsFields::of(rt.document().bridge);
    r.controls.record.aux = 2;
    r.controls.record.range = Range{1600, 2100};

    const SetupReply rep = applySetupRequest(rt, r);
    TEST_ASSERT_TRUE(rep.ok());
    TEST_ASSERT_EQUAL_UINT8(2, rt.document().bridge.record.aux);
    TEST_ASSERT_EQUAL_STRING("triklet", rt.document().bridge.setupSsid);

    // Persisted: a fresh runtime over the same blobs reads it back.
    ConfigRuntime again;
    again.begin();
    TEST_ASSERT_EQUAL_UINT8(2, again.document().bridge.record.aux);

    char buf[128];
    TEST_ASSERT_TRUE(writeReplyJson(rep, buf, sizeof buf) > 0);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true,\"status\":\"Ok\"}", buf);
}

// The Config tab's Save Changes commits its three
// fields together, and Save Changes on the Controls tab leaves all three as
// they stand -- that tab carries the controls and nothing else.
static void the_config_save_commits_its_three_fields_together()
{
    ConfigRuntime rt;
    rt.begin();
    TEST_ASSERT_TRUE(rt.document().bridge.cameraFunction);
    TEST_ASSERT_TRUE(rt.document().bridge.osdSend);

    SetupRequest cfg;
    cfg.kind = SetupRequest::Kind::SaveConfig;
    cfg.config = ConfigFields::of(rt.document().bridge);
    cfg.config.cameraFunction = false;
    cfg.config.osdSend = false;
    TEST_ASSERT_TRUE(parseSetupSsid("Quad 7", cfg.config.setupSsid));
    TEST_ASSERT_TRUE(applySetupRequest(rt, cfg).ok());
    TEST_ASSERT_FALSE(rt.document().bridge.cameraFunction);
    TEST_ASSERT_FALSE(rt.document().bridge.osdSend);
    TEST_ASSERT_EQUAL_STRING("Quad 7", rt.document().bridge.setupSsid);
    TEST_ASSERT_FALSE(rt.document().bridge.record.assigned()); // the controls are not the tab's

    SetupRequest save;
    save.kind = SetupRequest::Kind::SaveControls;
    save.controls = ControlsFields::of(rt.document().bridge);
    save.controls.record.aux = 2;
    save.controls.record.range = Range{1600, 2100};
    TEST_ASSERT_TRUE(applySetupRequest(rt, save).ok());
    TEST_ASSERT_FALSE_MESSAGE(rt.document().bridge.cameraFunction, "Save Changes turned the camera function back on");
    TEST_ASSERT_FALSE_MESSAGE(rt.document().bridge.osdSend, "Save Changes turned OSD sending back on");
    TEST_ASSERT_EQUAL_STRING("Quad 7", rt.document().bridge.setupSsid);

    // Persisted: the next start reads all three back, which is when two of
    // them are in force and a boot with sending off writes
    // nothing.
    ConfigRuntime again;
    again.begin();
    TEST_ASSERT_FALSE(again.document().bridge.cameraFunction);
    TEST_ASSERT_FALSE(again.document().bridge.osdSend);
    TEST_ASSERT_EQUAL_STRING("Quad 7", again.document().bridge.setupSsid);

    SetupRequest back;
    back.kind = SetupRequest::Kind::SaveConfig;
    back.config = ConfigFields::of(again.document().bridge);
    back.config.cameraFunction = true;
    back.config.osdSend = true;
    TEST_ASSERT_TRUE(applySetupRequest(again, back).ok());
    TEST_ASSERT_TRUE(again.document().bridge.cameraFunction);
    TEST_ASSERT_TRUE(again.document().bridge.osdSend);
    TEST_ASSERT_EQUAL_STRING("Quad 7", again.document().bridge.setupSsid);
}

// The card says when a committed change is waiting for the next start: the
// document's value beside the one this boot latched.
static void a_camera_function_change_waits_for_the_next_start_on_the_page()
{
    SetupSnapshot s = firstBoot();
    s.bridge.cameraFunction = false;
    s.cameraFunctionAtBoot = true;
    char buf[kSnapshotJsonBytes];
    const uint16_t n = writeSnapshotJson(s, buf, sizeof buf);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_TRUE(has(buf, "\"cameraFunction\":{\"on\":false,\"atBoot\":true}"));
}

// A saved name is the stored one, and the page is told
// both names -- the stored one and the one the AP was raised under, which this
// session keeps.
static void a_saved_network_name_is_stored_and_the_raised_one_stands()
{
    ConfigRuntime rt;
    rt.begin();

    SetupRequest name;
    name.kind = SetupRequest::Kind::SaveConfig;
    name.config = ConfigFields::of(rt.document().bridge);
    TEST_ASSERT_TRUE(parseSetupSsid("Quad 7 \"nose\"", name.config.setupSsid));
    TEST_ASSERT_TRUE(applySetupRequest(rt, name).ok());
    TEST_ASSERT_EQUAL_STRING("Quad 7 \"nose\"", rt.document().bridge.setupSsid);
    TEST_ASSERT_TRUE(rt.document().bridge.osdSend);

    ConfigRuntime again;
    again.begin();
    TEST_ASSERT_EQUAL_STRING("Quad 7 \"nose\"", again.document().bridge.setupSsid);

    SnapshotGatherer page;
    SnapshotSources src;
    src.apIp = "10.0.0.1";
    src.apSsid = "triklet";
    Diagnostics none;
    page.gather(src, again.document(), again.pairs(), none);
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(page.snapshot(), buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"ssid\":\"Quad 7 \\\"nose\\\"\",\"raised\":\"triklet\""));
}

// What a name may hold is the commit's to refuse, with its field and
// reason; a name too long for the field never reaches it cut short.
static void a_network_name_the_document_refuses_is_named_and_changes_nothing()
{
    ConfigRuntime rt;
    rt.begin();

    SetupRequest r;
    r.kind = SetupRequest::Kind::SaveConfig;
    r.config = ConfigFields::of(rt.document().bridge);
    TEST_ASSERT_TRUE(parseSetupSsid("", r.config.setupSsid));
    SetupReply rep = applySetupRequest(rt, r);
    TEST_ASSERT_FALSE(rep.ok());
    TEST_ASSERT_EQUAL((int)ConfigField::SetupSsid, (int)rep.verdict.field);
    TEST_ASSERT_EQUAL((int)ConfigReason::SsidLength, (int)rep.verdict.reason);

    TEST_ASSERT_TRUE(parseSetupSsid("caf\xC3\xA9", r.config.setupSsid));
    rep = applySetupRequest(rt, r);
    TEST_ASSERT_FALSE(rep.ok());
    TEST_ASSERT_EQUAL((int)ConfigReason::SsidCharset, (int)rep.verdict.reason);
    TEST_ASSERT_EQUAL_STRING("triklet", rt.document().bridge.setupSsid);

    char out[kSetupSsidChars + 1];
    TEST_ASSERT_TRUE(parseSetupSsid("12345678901234567890123456789012", out));
    TEST_ASSERT_FALSE(parseSetupSsid("123456789012345678901234567890123", out));
    TEST_ASSERT_FALSE(parseSetupSsid(nullptr, out));
}

static void a_refused_save_changes_nothing_and_names_the_field()
{
    ConfigRuntime rt;
    rt.begin();

    SetupRequest r;
    r.kind = SetupRequest::Kind::SaveControls;
    r.controls = ControlsFields::of(rt.document().bridge);
    r.controls.record.aux = 2;
    r.controls.record.range = Range{2100, 1600}; // not ordered

    const SetupReply rep = applySetupRequest(rt, r);
    TEST_ASSERT_FALSE(rep.ok());
    TEST_ASSERT_EQUAL(CommitStatus::Invalid, rep.status);
    TEST_ASSERT_EQUAL(ConfigField::RecordControl, rep.verdict.field);
    TEST_ASSERT_EQUAL(ConfigReason::RangeNotOrdered, rep.verdict.reason);
    TEST_ASSERT_EQUAL_UINT8(0, rt.document().bridge.record.aux);

    char buf[160];
    TEST_ASSERT_TRUE(writeReplyJson(rep, buf, sizeof buf) > 0);
    TEST_ASSERT_EQUAL_STRING(
        "{\"ok\":false,\"status\":\"Invalid\",\"field\":\"RecordControl\",\"reason\":\"RangeNotOrdered\",\"slot\":0}",
        buf);
}

// ---- the Cameras tab ----------------------------------------

// A runtime with cameras paired into slots 1..n, as the Pair sheet leaves it.
void pairCameras(ConfigRuntime &rt, uint8_t n)
{
    for (uint8_t s = 1; s <= n; s++)
    {
        CameraRecord r;
        r.slot = s;
        r.model = CameraModel::GoPro;
        r.bondLen = kCameraBondBytes;
        for (uint8_t i = 0; i < kCameraBondBytes; i++)
            r.bond[i] = (uint8_t)(0xA0 + s + i);
        TEST_ASSERT_TRUE(rt.persistPaired(r));
    }
}

// One row as the document holds it, for a Save that changes one thing.
CameraFields rowOf(const ConfigRuntime &rt, uint8_t slot)
{
    const CameraConfig &c = rt.document().cameras[slot - 1];
    CameraFields f;
    f.present = true;
    memcpy(f.cameraName, c.cameraName, sizeof f.cameraName);
    memcpy(f.osdName, c.osdName, sizeof f.osdName);
    f.priorityRank = c.priorityRank;
    return f;
}

SetupReply saveCameras(ConfigRuntime &rt, const CamerasFields &fields)
{
    SetupRequest r;
    r.kind = SetupRequest::Kind::SaveCameras;
    r.cameras = fields;
    return applySetupRequest(rt, r);
}

static void the_cameras_form_decodes_rows_uppercases_and_refuses_the_rest()
{
    CamerasForm f;
    TEST_ASSERT_FALSE_MESSAGE(f.complete(), "an empty form is not a Save");

    TEST_ASSERT_TRUE(f.set("name1", "Front GoPro"));
    TEST_ASSERT_TRUE(f.set("osd1", "frnt"));
    TEST_ASSERT_TRUE(f.set("rank1", "2"));
    TEST_ASSERT_TRUE(f.complete());
    TEST_ASSERT_EQUAL_STRING("Front GoPro", f.fields().slots[0].cameraName);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("FRNT", f.fields().slots[0].osdName, "the OSD name was not uppercased");
    TEST_ASSERT_EQUAL_UINT8(2, f.fields().slots[0].priorityRank);

    // Twenty characters, and not twenty-one.
    TEST_ASSERT_TRUE(f.set("name2", "12345678901234567890"));
    TEST_ASSERT_FALSE(f.set("name2", "123456789012345678901"));
    TEST_ASSERT_EQUAL_STRING("12345678901234567890", f.fields().slots[1].cameraName);
    TEST_ASSERT_FALSE(f.set("name2", "tab\there"));
    TEST_ASSERT_FALSE_MESSAGE(f.complete(), "a row with only a name completed the form");

    TEST_ASSERT_FALSE(f.set("osd2", "abcde")); // Four at most
    TEST_ASSERT_FALSE(f.set("rank2", "9"));
    TEST_ASSERT_FALSE(f.set("rank2", "12"));
    TEST_ASSERT_FALSE(f.set("name9", "x"));
    TEST_ASSERT_FALSE(f.set("name", "x"));
    TEST_ASSERT_FALSE(f.set("name1x", "x"));
    TEST_ASSERT_FALSE(f.set("record.aux", "2")); // the Controls tab's
}

// The OSD-name rules at the commit: FRNT accepted; RE-AR and an empty name
// refused; a duplicate refused naming the camera that holds it; another slot's
// CAMn refused naming that slot; renaming and reordering leave it alone.
static void save_cameras_applies_the_osd_name_rules_and_names_the_holder()
{
    ConfigRuntime rt;
    rt.begin();
    pairCameras(rt, 2);
    TEST_ASSERT_EQUAL_STRING("CAM2", rt.document().cameras[1].osdName);

    CamerasFields f;
    f.slots[0] = rowOf(rt, 1);
    strcpy(f.slots[0].osdName, "FRNT");
    TEST_ASSERT_TRUE(saveCameras(rt, f).ok());
    TEST_ASSERT_EQUAL_STRING("FRNT", rt.document().cameras[0].osdName);

    CamerasFields dup;
    dup.slots[1] = rowOf(rt, 2);
    strcpy(dup.slots[1].osdName, "FRNT");
    SetupReply rep = saveCameras(rt, dup);
    TEST_ASSERT_FALSE(rep.ok());
    TEST_ASSERT_EQUAL(ConfigReason::OsdNameNotUnique, rep.verdict.reason);
    TEST_ASSERT_EQUAL_UINT8(2, rep.verdict.slot);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, rep.verdict.holder, "the refusal did not name the holder");
    char buf[200];
    TEST_ASSERT_TRUE(writeReplyJson(rep, buf, sizeof buf) > 0);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false,\"status\":\"Invalid\",\"field\":\"CameraOsdName\","
                             "\"reason\":\"OsdNameNotUnique\",\"slot\":2,\"holder\":1}",
                             buf);
    TEST_ASSERT_EQUAL_STRING("CAM2", rt.document().cameras[1].osdName);

    CamerasFields bad;
    bad.slots[1] = rowOf(rt, 2);
    strcpy(bad.slots[1].osdName, "RE-A");
    TEST_ASSERT_EQUAL(ConfigReason::OsdNameCharset, saveCameras(rt, bad).verdict.reason);
    strcpy(bad.slots[1].osdName, "");
    TEST_ASSERT_EQUAL(ConfigReason::OsdNameLength, saveCameras(rt, bad).verdict.reason);
    // CAM1 is free while slot 1 wears FRNT, and slot 2 may take it.
    strcpy(bad.slots[1].osdName, "CAM1");
    TEST_ASSERT_TRUE(saveCameras(rt, bad).ok());
    TEST_ASSERT_EQUAL_STRING("CAM1", rt.document().cameras[1].osdName);

    // Renaming the camera and reordering the two leave the OSD names as they are.
    CamerasFields order;
    order.slots[0] = rowOf(rt, 1);
    order.slots[1] = rowOf(rt, 2);
    strcpy(order.slots[0].cameraName, "Chest");
    order.slots[0].priorityRank = 2;
    order.slots[1].priorityRank = 1;
    TEST_ASSERT_TRUE(saveCameras(rt, order).ok());
    TEST_ASSERT_EQUAL_STRING("FRNT", rt.document().cameras[0].osdName);
    TEST_ASSERT_EQUAL_STRING("Chest", rt.document().cameras[0].cameraName);
    TEST_ASSERT_EQUAL_UINT8(1, rt.document().cameras[1].priorityRank);

    // A row for a slot nothing holds is refused at the commit.
    CamerasFields ghost;
    ghost.slots[4].present = true;
    strcpy(ghost.slots[4].osdName, "GHST");
    ghost.slots[4].priorityRank = 3;
    TEST_ASSERT_FALSE(saveCameras(rt, ghost).ok());
}

// The live monitor's rows, and the distinction the page has to draw: an action
// with no live control is NULL -- nothing configured, or a control type that
// action does not support -- which is not the same as one configured and
// resting outside its range.
static void an_action_with_no_live_control_is_null_on_the_monitor()
{
    SetupSnapshot s = firstBoot();
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE_MESSAGE(has(buf, "\"monitor\":{\"record\":null,\"mode\":null,\"switchCamera\":null}"),
                             "an unconfigured bridge drew monitor rows it has no controls for");
}

// The hysteresis thresholds actually applied, as the evaluator reports them,
// and the fixed axis's open side as null rather than as the sentinel that
// makes the comparison vacuous. A page that read 4294967295 us would draw a
// band off the end of an axis that stops at 2100.
static void the_monitor_publishes_the_thresholds_and_calls_an_open_side_open()
{
    SetupSnapshot s = firstBoot();
    ControlMonitor &m = s.controls[(uint8_t)ControlAction::Record];
    m.live = true;
    m.reading.thresholds = RangeEvaluator::thresholdsOf(Range{1700, 2100});
    m.reading.active = true;
    m.reading.region = 1;
    m.reading.baselined = true;

    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(balanced(buf));
    TEST_ASSERT_TRUE_MESSAGE(
        has(buf, "\"record\":{\"enter\":[1710,null],\"leave\":[1690,null],"
                 "\"active\":true,\"region\":1,\"baselined\":true,\"event\":null}"),
        "the monitor row did not carry the evaluator's thresholds with the open side as null");
}

// The three clocks the snapshot carries -- the uptime, the sample's age and an
// event's age -- move every publication without anything the page shows
// changing; setupService publishes such a document only once a second.
static void a_snapshot_whose_clocks_alone_moved_keeps_its_digest()
{
    SetupSnapshot s = firstBoot();
    ControlMonitor &m = s.controls[(uint8_t)ControlAction::Mode];
    m.live = true;
    m.reading.baselined = true;
    m.event = ControlEvent(ControlEventKind::Press);
    m.eventAgeMs = 240;

    char buf[kSnapshotJsonBytes];
    uint32_t before = 0, after = 0, moved = 0;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf, &before) > 0);
    s.uptimeMs += 200;
    s.sampleAgeMs += 200;
    m.eventAgeMs += 200;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf, &after) > 0);
    TEST_ASSERT_EQUAL_HEX32(before, after);

    // A second press of the same kind is a change, though its age is young again.
    uint32_t again = 0;
    m.eventAgeMs = 0;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf, &again) > 0);
    TEST_ASSERT_NOT_EQUAL(before, again);
    m.eventAgeMs = 440;

    // A channel that moved is a change.
    s.sample.values[0]++;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf, &moved) > 0);
    TEST_ASSERT_NOT_EQUAL(before, moved);
}

// A press is an edge, and the cadences do not line up -- so it is
// carried with an AGE and the page decides how long to show it. Before the
// control has produced anything the event is null, which is not the same as a
// press of age zero.
static void a_would_be_press_travels_with_its_age()
{
    SetupSnapshot s = firstBoot();
    ControlMonitor &m = s.controls[(uint8_t)ControlAction::Mode];
    m.live = true;
    m.reading.baselined = true;
    m.event = ControlEvent(ControlEventKind::Region, CameraMode::Photo);
    m.eventAgeMs = 240;

    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    // An event that was not delivered (no active camera, or an Identify
    // running) is published with `sent` FALSE, not with the field left out.
    // The page tells "would send" from "sent" by reading it, so an event that
    // omitted it would read as delivered on any page that treated a missing
    // field as unknown.
    TEST_ASSERT_TRUE_MESSAGE(
        has(buf, "\"event\":{\"kind\":\"Region\",\"region\":\"Photo\",\"ageMs\":240,\"sent\":false}"),
        "the last event did not reach the page with its age and its undelivered mark");

    // The same event, delivered. Only the mark differs -- Setup observes the
    // real control path, so the press shown and the press delivered are one
    // press.
    m.pressSent = true;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE_MESSAGE(
        has(buf, "\"event\":{\"kind\":\"Region\",\"region\":\"Photo\",\"ageMs\":240,\"sent\":true}"),
        "a delivered press did not reach the page marked as one");
}

// Controls operating the camera in Setup, through the gatherer: `sent` is the
// session's answer about THIS event, carried onto the row beside it. The
// gatherer decides nothing -- it must not, for instance, conclude delivery
// from an active camera, because the routing gate is read when the event is
// ROUTED (an Identify may have started) and can have changed by the time the
// snapshot is gathered.
static void the_gatherer_carries_whether_a_press_was_delivered()
{
    // No ControlSet: the event rows are gathered from `controlEvents` alone and
    // a null `controls` only leaves `live`/`reading` at their defaults, which
    // this case asserts nothing about.
    ControlEventRecord events[kControlActions];
    events[(uint8_t)ControlAction::Record].ev = ControlEvent(ControlEventKind::Press);
    events[(uint8_t)ControlAction::Record].atMs = 900;
    events[(uint8_t)ControlAction::Record].sent = true;
    events[(uint8_t)ControlAction::Mode].ev = ControlEvent(ControlEventKind::Press);
    events[(uint8_t)ControlAction::Mode].atMs = 900; // observed only

    SnapshotSources src;
    src.now = 1000;
    src.controlEvents = events;

    SnapshotGatherer g;
    const SetupSnapshot &s = g.gather(src, ConfigDocument(), PairSet(), Diagnostics());

    TEST_ASSERT_TRUE_MESSAGE(s.controls[(uint8_t)ControlAction::Record].pressSent,
                             "a delivered press was not carried as one");
    TEST_ASSERT_FALSE_MESSAGE(
        s.controls[(uint8_t)ControlAction::Mode].pressSent,
        "an observed press was marked delivered");
}

// One implementation, not a re-approximation, through the gatherer: the rows
// are read from the ONE ControlSet the bridge decides on, not assembled from
// the document beside it. The Selector is the case that tells the two apart --
// its edge is the boundary and an open top, and its ControlConfig stores a
// range it never uses.
static void the_gatherer_reads_each_control_from_the_set()
{
    BridgeConfig b;
    b.record.kind = ControlKind::Trigger;
    b.record.aux = 1;
    b.record.range = Range{1700, 2100};
    b.mode.kind = ControlKind::Selector;
    b.mode.aux = 2;
    b.mode.boundaryUs = 1500;
    b.mode.cycleLow = true;
    b.mode.range = Range{111, 222}; // stored, and never what it acts on

    ControlSet set;
    set.configure(b);

    ControlEventRecord events[kControlActions];

    SnapshotSources src;
    src.now = 1000;
    src.controls = &set;
    src.controlEvents = events;

    SnapshotGatherer g;
    const SetupSnapshot &s = g.gather(src, ConfigDocument(), PairSet(), Diagnostics());

    const ControlMonitor &rec = s.controls[(uint8_t)ControlAction::Record];
    TEST_ASSERT_TRUE(rec.live);
    TEST_ASSERT_EQUAL_UINT32(1710u, rec.reading.thresholds.enterFrom);

    const ControlMonitor &sel = s.controls[(uint8_t)ControlAction::Mode];
    TEST_ASSERT_TRUE(sel.live);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1510u, sel.reading.thresholds.enterFrom,
                                     "the Selector row was built from the stored range");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(RangeEvaluator::kOpen, sel.reading.thresholds.enterTo,
                                     "the Selector's high region was given a top");

    TEST_ASSERT_FALSE_MESSAGE(s.controls[(uint8_t)ControlAction::SwitchCamera].live,
                              "an unassigned action was given a live row");

    // The session's marker, turned into an age by the gatherer and by nothing
    // else: the set does not remember an event.
    events[(uint8_t)ControlAction::Record].ev = ControlEvent(ControlEventKind::Press);
    events[(uint8_t)ControlAction::Record].atMs = 800;
    src.now = 1250;
    const SetupSnapshot &s2 = g.gather(src, ConfigDocument(), PairSet(), Diagnostics());
    TEST_ASSERT_TRUE(s2.controls[(uint8_t)ControlAction::Record].haveEvent());
    TEST_ASSERT_EQUAL_UINT32(450u, s2.controls[(uint8_t)ControlAction::Record].eventAgeMs);
}

// The page reads the update from the snapshot and from the upload's
// own answer, and the two are one shape.
void the_update_is_one_shape_in_the_snapshot_and_in_its_replies()
{
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(firstBoot(), buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"update\":{\"state\":\"Idle\",\"reason\":\"\",\"candidate\":\"\",\"elrs\":false,\"restore\":false}"));

    SetupSnapshot s = firstBoot();
    s.update.state = UpdateState::Warning;
    strcpy(s.update.candidate, "rr2");
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"update\":{\"state\":\"Warning\",\"reason\":\"\",\"candidate\":\"rr2\",\"elrs\":false,\"restore\":false}"));

    char reply[kUpdateJsonBytes];
    TEST_ASSERT_TRUE(writeUpdateJson(s.update, reply, sizeof reply) > 0);
    TEST_ASSERT_EQUAL_STRING("{\"state\":\"Warning\",\"reason\":\"\",\"candidate\":\"rr2\",\"elrs\":false,\"restore\":false}", reply);

    // The image's form and what this hardware takes ride the same shape.
    s.update.expressLrs = true;
    s.update.restore = true;
    TEST_ASSERT_TRUE(writeUpdateJson(s.update, reply, sizeof reply) > 0);
    TEST_ASSERT_EQUAL_STRING(
        "{\"state\":\"Warning\",\"reason\":\"\",\"candidate\":\"rr2\",\"elrs\":true,\"restore\":true}", reply);

    // The longest reply fits the buffer the server answers from.
    UpdateStatus longest;
    longest.state = UpdateState::Warning;
    memset(longest.candidate, '"', TargetScan::kNameChars);
    TEST_ASSERT_TRUE(writeUpdateJson(longest, reply, sizeof reply) > 0);
    TEST_ASSERT_EQUAL(0, writeUpdateJson(longest, reply, 40));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_header_ranks_fc_problem_over_warnings_over_the_plain_word);
    RUN_TEST(json_out_escapes_and_separates);
    RUN_TEST(json_out_refuses_a_document_that_does_not_fit);
    RUN_TEST(json_out_digest_skips_clocks_only);
    RUN_TEST(a_snapshot_whose_clocks_alone_moved_keeps_its_digest);
    RUN_TEST(a_first_boot_snapshot_serialises_every_card);
    RUN_TEST(no_entry_and_no_sample_are_null_and_empty_not_absent);
    RUN_TEST(the_active_camera_serialises_what_the_camera_reported);
    RUN_TEST(a_held_camera_that_has_reported_nothing_is_offline_and_connected);
    RUN_TEST(the_camera_list_serialises_in_priority_order_with_presence);
    RUN_TEST(the_pair_sheet_serialises_the_scan_and_the_bind);
    RUN_TEST(a_bond_id_round_trips_and_refuses_anything_else);
    RUN_TEST(a_refusal_is_named);
    RUN_TEST(a_maximal_snapshot_fits_the_bound);
    RUN_TEST(a_section_left_out_is_absent_and_the_rest_unchanged);
    RUN_TEST(the_gatherer_keeps_the_last_sample_and_its_age);
    RUN_TEST(no_identify_operation_is_null_not_absent);
    RUN_TEST(an_open_identify_names_its_action_state_and_both_bounds);
    RUN_TEST(the_two_identify_rejections_reach_the_page_apart);
    RUN_TEST(the_identify_action_decodes_by_name_and_refuses_the_rest);
    RUN_TEST(the_gatherer_copies_its_sources_and_counts_the_paired_set);
    RUN_TEST(the_gatherer_reads_the_open_identify_operation);
    RUN_TEST(an_action_with_no_live_control_is_null_on_the_monitor);
    RUN_TEST(the_monitor_publishes_the_thresholds_and_calls_an_open_side_open);
    RUN_TEST(a_would_be_press_travels_with_its_age);
    RUN_TEST(the_gatherer_carries_whether_a_press_was_delivered);
    RUN_TEST(the_gatherer_reads_each_control_from_the_set);
    RUN_TEST(the_form_decodes_the_tabs_fields_and_refuses_the_rest);
    RUN_TEST(save_controls_commits_the_tabs_fields_and_nothing_else);
    RUN_TEST(a_refused_save_changes_nothing_and_names_the_field);
    RUN_TEST(the_config_save_commits_its_three_fields_together);
    RUN_TEST(a_camera_function_change_waits_for_the_next_start_on_the_page);
    RUN_TEST(a_saved_network_name_is_stored_and_the_raised_one_stands);
    RUN_TEST(a_network_name_the_document_refuses_is_named_and_changes_nothing);
    RUN_TEST(the_cameras_form_decodes_rows_uppercases_and_refuses_the_rest);
    RUN_TEST(save_cameras_applies_the_osd_name_rules_and_names_the_holder);
    RUN_TEST(the_update_is_one_shape_in_the_snapshot_and_in_its_replies);
    return UNITY_END();
}
