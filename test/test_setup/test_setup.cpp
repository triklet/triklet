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

static void the_header_ranks_fc_problem_over_warnings_over_the_plain_word()
{
    Diagnostics d;
    TEST_ASSERT_EQUAL(HeaderSummary::Setup, headerSummaryFor(d));

    d.raise(Condition::ConfigReset, CapabilityState::Failed);
    TEST_ASSERT_EQUAL(HeaderSummary::CheckWarnings, headerSummaryFor(d));

    d.raise(Condition::FcNeverDetected, CapabilityState::Failed);
    TEST_ASSERT_EQUAL(HeaderSummary::FcProblem, headerSummaryFor(d));

    Diagnostics e;
    e.raise(Condition::OsdUnavailable, CapabilityState::Disabled);
    TEST_ASSERT_EQUAL(HeaderSummary::Setup, headerSummaryFor(e));

    e.raise(Condition::ActiveCameraOffline, CapabilityState::Failed, 1);
    e.raise(Condition::NoCameraDetectable, CapabilityState::Failed);
    TEST_ASSERT_EQUAL(HeaderSummary::Setup, headerSummaryFor(e));
}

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
    TEST_ASSERT_TRUE(strlen(buf) < sizeof buf);
}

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
    TEST_ASSERT_EQUAL_HEX32(young, old);
    TEST_ASSERT_NOT_EQUAL(young, ageAndValue(buf, sizeof buf, 5, 8));
}

static uint16_t listOfThree(JsonOut &j)
{
    j.beginObject();
    j.key("list");
    j.beginArray();
    j.integer(-42);
    j.str("q\"b");
    j.boolean(true);
    j.endArray();
    j.endObject();
    return j.length();
}

static void a_json_window_writes_its_bytes_and_stops_at_its_end()
{
    char whole[64];
    JsonOut all(whole, sizeof whole);
    const uint16_t n = listOfThree(all);
    TEST_ASSERT_EQUAL_STRING("{\"list\":[-42,\"q\\\"b\",true]}", whole);
    TEST_ASSERT_FALSE(all.past());

    char part[8];
    memset(part, '#', sizeof part);
    JsonOut some = JsonOut::window(part, 5, 3);
    TEST_ASSERT_FALSE(some.past());
    TEST_ASSERT_EQUAL_UINT16(8, listOfThree(some));
    TEST_ASSERT_TRUE(some.past());
    TEST_ASSERT_TRUE(some.ok());
    TEST_ASSERT_EQUAL_MEMORY(whole + 3, part, 5);
    TEST_ASSERT_EQUAL_CHAR('#', part[5]);

    memset(part, '#', sizeof part);
    JsonOut last = JsonOut::window(part, sizeof part, (uint16_t)(n - 2));
    TEST_ASSERT_EQUAL_UINT16(n, listOfThree(last));
    TEST_ASSERT_FALSE(last.past());
    TEST_ASSERT_EQUAL_MEMORY(whole + n - 2, part, 2);
    TEST_ASSERT_EQUAL_CHAR('#', part[2]);
}

static uint16_t everyKind(JsonOut &j)
{
    j.beginObject();
    j.key("a");
    j.integer(-42);
    j.key("b");
    j.unsignedInteger(4294967295u);
    j.key("c\x01");
    j.str("q\"b");
    j.key("d");
    j.beginArray();
    j.integer(7);
    j.unsignedInteger(8);
    j.endArray();
    j.endObject();
    return j.length();
}

static void a_full_window_has_the_document_s_bytes_whatever_follows_it()
{
    char whole[64];
    JsonOut all(whole, sizeof whole);
    const uint16_t n = everyKind(all);
    TEST_ASSERT_EQUAL_STRING("{\"a\":-42,\"b\":4294967295,\"c\\u0001\":\"q\\\"b\",\"d\":[7,8]}", whole);
    for (uint16_t from = 0; from < n; from++)
    {
        for (uint16_t cap = 1; from + cap < n; cap++)
        {
            char part[64];
            memset(part, '#', sizeof part);
            JsonOut w = JsonOut::window(part, cap, from);
            TEST_ASSERT_EQUAL_UINT16(from + cap, everyKind(w));
            TEST_ASSERT_TRUE(w.past());
            TEST_ASSERT_TRUE(w.ok());
            TEST_ASSERT_EQUAL_MEMORY(whole + from, part, cap);
            TEST_ASSERT_EQUAL_CHAR('#', part[cap]);
        }
    }
}

static void a_json_measure_writes_nothing_and_has_the_length_and_the_digest()
{
    char whole[64];
    JsonOut all(whole, sizeof whole);
    const uint16_t n = listOfThree(all);

    JsonOut measure = JsonOut::measure();
    TEST_ASSERT_EQUAL_UINT16(n, listOfThree(measure));
    TEST_ASSERT_TRUE(measure.ok());
    TEST_ASSERT_FALSE(measure.past());
    TEST_ASSERT_EQUAL_HEX32(all.digest(), measure.digest());
}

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
    TEST_ASSERT_TRUE(has(buf, "\"maxAux\":14,\"record\":{\"kind\":0,\"aux\":0,"));
    TEST_ASSERT_TRUE(has(buf, "\"network\":{\"ssid\":\"triklet\",\"raised\":\"triklet\",\"ip\":\"10.0.0.1\",\"apUp\":true}"));
    TEST_ASSERT_TRUE(has(buf, "\"osd\":{\"status\":\"FRNT REC 01:05\",\"media\":\"\"}"));
    TEST_ASSERT_FALSE(has(buf, "\"osdFlight\""));
    TEST_ASSERT_FALSE(has(buf, "\"liveTest\""));
    TEST_ASSERT_TRUE(has(buf, "\"cameraFunction\":{\"on\":true,\"atBoot\":true}"));
    TEST_ASSERT_TRUE(has(buf, "\"target\":\"BETAFPV SuperD\",\"firmware\":\"0.6.0 (bd53db5)\""));
    TEST_ASSERT_TRUE(has(buf, "\"cameras\":{\"paired\":0,\"bonds\":0,\"active\":null,\"list\":[]}"));
    TEST_ASSERT_TRUE(has(buf, "{\"c\":11,\"state\":1,\"detail\":0,\"guidance\":6}"));
    char row[96];
    snprintf(row, sizeof row, "{\"c\":%d,\"state\":%d,\"detail\":0,\"guidance\":%d}", (int)Condition::PairingLost,
             (int)CapabilityState::Failed, (int)Diagnostics::guidanceFor(Condition::PairingLost));
    TEST_ASSERT_TRUE(has(buf, row));
}

static void a_betaflight_version_is_written_as_its_release()
{
    SetupSnapshot s = firstBoot();
    s.variant = FcVariant::Betaflight;
    s.version = FcVersion{25, 12, 5};
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"version\":\"2025.12.5\",\"minVersion\":\"2025.12.5\""));

    s.fc = FcState::UnsupportedVersion;
    s.version = FcVersion{4, 5, 1};
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"version\":\"4.5.1\",\"minVersion\":\"2025.12.5\""));
}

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
                              "\"model\":1,\"support\":1,\"state\":\"Rec\",\"offline\":false,"
                              "\"link\":\"Connected\",\"mode\":\"Video\",\"battery\":100,\"capacity\":60,"
                              "\"unit\":\"Minutes\",\"recordingS\":3600}"));

    s.truth = CameraTruth();
    s.truth.observeLink(1, CameraLinkState::Connecting, 5000);
    s.activeLink = CameraLinkState::Connecting;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"state\":\"Connecting\",\"offline\":true,\"link\":\"Connecting\",\"mode\":null,"
                              "\"battery\":null,\"capacity\":null,\"unit\":null,\"recordingS\":null}"));
}

static void a_held_camera_that_has_reported_nothing_is_offline_and_connected()
{
    SetupSnapshot s = firstBoot();
    s.haveActive = true;
    s.active.slot = 1;
    s.truth.observeLink(true, CameraLinkState::Connected, 5000);
    s.activeLink = CameraLinkState::Connected;

    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"state\":\"Connecting\",\"offline\":true,\"link\":\"Connected\","));

    s.truth.observeLink(true, CameraLinkState::Idle, 5000);
    s.activeLink = CameraLinkState::Idle;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"state\":\"CamLost\",\"offline\":true,\"link\":\"Idle\","));
}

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
    TEST_ASSERT_TRUE(has(buf, "\"list\":[{\"slot\":2,\"name\":\"Chest\",\"osdName\":\"CHST\",\"model\":1,"
                              "\"support\":1,\"lacks\":0,\"presence\":3},"
                              "{\"slot\":1,\"name\":\"Front\",\"osdName\":\"FRNT\",\"model\":2,"
                              "\"support\":1,\"lacks\":0,\"presence\":4}]"));

    s.presenceCurrent = false;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"support\":1,\"lacks\":0,\"presence\":null},"));
}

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
    TEST_ASSERT_TRUE(has(buf, "\"candidates\":[{\"id\":\"791020304050-1\",\"model\":1,"
                              "\"name\":\"GoPro 1234\",\"rssi\":-61,\"awake\":null,"
                              "\"support\":1}]"));

    s.candidates[0].identity = AdvertIdentity(CameraMaker::GoPro, CameraModel::Unknown);
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"model\":0,\"maker\":1,\"name\":\"GoPro 1234\""));
    TEST_ASSERT_TRUE(has(buf, "\"support\":0}]"));
    s.candidates[0].identity = AdvertIdentity(CameraMaker::Dji, CameraModel::OsmoAction5Pro);
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"model\":8,\"name\":\"GoPro 1234\""));
    TEST_ASSERT_TRUE(has(buf, "\"support\":0}]"));
    s.candidates[0].identity = AdvertIdentity(CameraMaker::Dji, CameraModel::OsmoAction6);
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"model\":10,\"name\":\"GoPro 1234\""));
    TEST_ASSERT_TRUE(has(buf, "\"support\":1}]"));

    s.scan = DiscoveryState::Idle;
    s.candidateCount = 0;
    s.pairOutcome = PairingOutcome::Paired;
    s.pairedSlot = 1;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"outcome\":\"Paired\",\"slot\":1,\"released\":0,\"approving\":false}"));

    s.substate = SetupSubstate::Pairing;
    s.pairOutcome = PairingOutcome::None;
    s.pairedSlot = 0;
    s.releasedSlot = 3;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"outcome\":\"None\",\"slot\":0,\"released\":3,\"approving\":false}"));

    s.awaitingApproval = true;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"released\":3,\"approving\":true}"));
}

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

static void a_refusal_is_named()
{
    SetupReply rep;
    rep.refusal = SetupRefusal::NotInList;
    TEST_ASSERT_FALSE(rep.ok());
    char buf[96];
    TEST_ASSERT_TRUE(writeReplyJson(rep, buf, sizeof buf) > 0);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false,\"refused\":\"NotInList\"}", buf);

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

static void no_identify_operation_is_null_not_absent()
{
    SetupSnapshot s;
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"identify\":null"));
}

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

static void the_two_identify_rejections_reach_the_page_apart()
{
    SetupSnapshot s = firstBoot();
    s.identifyState = ChannelIdentify::State::Rejected;
    char buf[kSnapshotJsonBytes];

    s.identifyRejection = ChannelIdentify::Rejection::Ambiguous;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"state\":\"Rejected\""));
    TEST_ASSERT_TRUE(has(buf, "\"rejection\":\"Ambiguous\""));

    s.identifyMoved = (1u << 1) | (1u << 5);
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"moved\":[2,6]"));
    s.identifyMoved = 0;

    s.identifyRejection = ChannelIdentify::Rejection::NoMovement;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"rejection\":\"NoMovement\""));
}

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

static SetupSnapshot maximal()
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
        s.candidates[i].identity = AdvertIdentity(CameraMaker::Dji, CameraModel::OsmoAction5Pro);
    }
    s.pairOutcome = PairingOutcome::BindTimeout;
    s.pairedSlot = 8;
    s.releasedSlot = 8;
    s.identifyAction = ControlAction::SwitchCamera;
    s.identifyState = ChannelIdentify::State::Rejected;
    s.identifyRejection = ChannelIdentify::Rejection::Ambiguous;
    s.identifyMoved = ((uint32_t)1 << ChannelIdentify::kMaxAux) - 1;
    s.identifyElapsedMs = 4294967295u;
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
    return s;
}

static void a_maximal_snapshot_fits_the_bound()
{
    const SetupSnapshot s = maximal();
    char buf[kSnapshotJsonBytes];
    const uint16_t n = writeSnapshotJson(s, buf, sizeof buf);
    printf("maximal snapshot %u bytes of %u\n", (unsigned)n, (unsigned)kSnapshotJsonBytes);
    TEST_ASSERT_TRUE_MESSAGE(n > 0, "the maximal snapshot did not fit kSnapshotJsonBytes");
    TEST_ASSERT_TRUE(balanced(buf));
    TEST_ASSERT_TRUE_MESSAGE(n < kSnapshotJsonBytes - 256, "less than 256 bytes of headroom");
}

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
    const char *wc = strstr(whole, "\"cameras\":{");
    const char *pc = strstr(part, "\"cameras\":{");
    TEST_ASSERT_EQUAL_STRING(wc, pc);
    TEST_ASSERT_TRUE(wholeDigest != partDigest);
}

static void windowsJoinIntoTheDocument(const SetupSnapshot &s, uint16_t sections)
{
    static char whole[kSnapshotJsonBytes];
    static char joined[kSnapshotJsonBytes];
    const uint16_t n = writeSnapshotJson(s, whole, sizeof whole, nullptr, sections);
    TEST_ASSERT_TRUE(n > 0);

    const uint16_t sizes[] = {1, 7, 64, 512, 1024, 1436};
    for (uint16_t size : sizes)
    {
        memset(joined, '#', sizeof joined);
        for (uint16_t from = 0; from < n; from += size)
        {
            const uint16_t want = (uint16_t)(n - from < size ? n - from : size);
            TEST_ASSERT_EQUAL_UINT16(want, snapshotJsonWindow(s, sections, from, joined + from, size));
        }
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(whole, joined, n, "a window's bytes are not the document's");
        const size_t end = (size_t)((n + size - 1) / size) * size;
        for (size_t i = n; i < end && i < sizeof joined; i++)
        {
            TEST_ASSERT_EQUAL_CHAR('#', joined[i]);
        }
    }
}

static void windows_of_any_size_join_into_the_document()
{
    windowsJoinIntoTheDocument(firstBoot(), SnapshotSection::All);
    windowsJoinIntoTheDocument(maximal(), SnapshotSection::All);
    windowsJoinIntoTheDocument(maximal(), SnapshotSection::All & ~(SnapshotSection::Network | SnapshotSection::Update));
}

static void a_measure_writes_nothing_and_has_the_length_and_the_digest()
{
    const SetupSnapshot s = maximal();
    static char whole[kSnapshotJsonBytes];
    uint32_t digest = 0;
    const uint16_t n = writeSnapshotJson(s, whole, sizeof whole, &digest);

    uint32_t measured = 0;
    TEST_ASSERT_EQUAL_UINT16(n, measureSnapshotJson(s, SnapshotSection::All, measured));
    TEST_ASSERT_EQUAL_HEX32(digest, measured);

    char past[4] = {'#', '#', '#', '#'};
    TEST_ASSERT_EQUAL_UINT16(0, snapshotJsonWindow(s, SnapshotSection::All, n, past, sizeof past));
    TEST_ASSERT_EQUAL_CHAR('#', past[0]);
}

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

static void the_gatherer_takes_the_host_s_highest_aux()
{
    SnapshotGatherer g;
    SnapshotSources src;
    const ConfigDocument doc = ConfigDefaults::make(PairSet());
    const PairSet pairs;
    const Diagnostics none;

    TEST_ASSERT_EQUAL_UINT8(ControlSample::kMaxAux, g.gather(src, doc, pairs, none).maxAux);
    src.maxAux = 8;
    const SetupSnapshot &s = g.gather(src, doc, pairs, none);
    TEST_ASSERT_EQUAL_UINT8(8, s.maxAux);
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE(has(buf, "\"maxAux\":8,"));
}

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

    src.now = 1900;
    const SetupSnapshot &s2 = g.gather(src, doc, pairs, none);
    TEST_ASSERT_TRUE(s2.haveSample);
    TEST_ASSERT_EQUAL_UINT32(900, s2.sampleAgeMs);
    TEST_ASSERT_EQUAL_UINT16(1700, s2.sample.values[2]);
}

static void a_sample_between_gathers_leaves_the_snapshot_as_gathered()
{
    SnapshotGatherer g;
    SnapshotSources src;
    const ConfigDocument doc = ConfigDefaults::make(PairSet());
    const PairSet pairs;
    const Diagnostics none;

    ControlSample sample;
    sample.count = 4;
    sample.values[2] = 1700;
    sample.valid = true;
    g.noteSample(sample, 1000);
    TEST_ASSERT_FALSE(g.snapshot().haveSample);

    src.now = 1300;
    g.gather(src, doc, pairs, none);
    sample.values[2] = 1200;
    g.noteSample(sample, 1400);
    TEST_ASSERT_EQUAL_UINT16(1700, g.snapshot().sample.values[2]);
    TEST_ASSERT_EQUAL_UINT32(300, g.snapshot().sampleAgeMs);

    src.now = 1500;
    const SetupSnapshot &s = g.gather(src, doc, pairs, none);
    TEST_ASSERT_EQUAL_UINT16(1200, s.sample.values[2]);
    TEST_ASSERT_EQUAL_UINT32(100, s.sampleAgeMs);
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
    TEST_ASSERT_TRUE(s.identifyState == ChannelIdentify::State::Idle);
    TEST_ASSERT_EQUAL_UINT32(0, s.identifyElapsedMs);
    TEST_ASSERT_FALSE(s.haveActive);

    GoProDriver gopro;
    CameraDrivers drivers;
    drivers.add(gopro);
    CameraScan camScan(drivers);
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

    TEST_ASSERT_TRUE(g.gather(src, doc, pairs, set).cameraFunctionAtBoot);
    src.cameraFunctionAtBoot = false;
    TEST_ASSERT_FALSE(g.gather(src, doc, pairs, set).cameraFunctionAtBoot);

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

    src.entry = nullptr;
    src.apIp = nullptr;
    const SetupSnapshot &t = g.gather(src, doc, pairs, set);
    TEST_ASSERT_FALSE(t.haveEntry);
    TEST_ASSERT_FALSE(t.haveActive);
    TEST_ASSERT_FALSE(t.apUp);
    TEST_ASSERT_EQUAL_STRING("", t.ip);
}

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

    TEST_ASSERT_FALSE(f.set("record.aux", "19"));
    TEST_ASSERT_FALSE(f.set("record.min", "16x0"));
    TEST_ASSERT_FALSE(f.set("record.kind", "Button"));
    TEST_ASSERT_FALSE(f.set("switchCamera.colour", "red"));
    TEST_ASSERT_FALSE(f.set("setupSsid", "x"));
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
    TEST_ASSERT_EQUAL_UINT16(7, c.enabledModes);

    TEST_ASSERT_FALSE(f.complete());
    ControlsForm whole;
    postWhole(whole, ControlsFields::of(ConfigDefaults::make(PairSet()).bridge));
    TEST_ASSERT_TRUE(whole.complete());
}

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

    ConfigRuntime again;
    again.begin();
    TEST_ASSERT_EQUAL_UINT8(2, again.document().bridge.record.aux);

    char buf[128];
    TEST_ASSERT_TRUE(writeReplyJson(rep, buf, sizeof buf) > 0);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true,\"status\":\"Ok\"}", buf);
}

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
    TEST_ASSERT_FALSE(rt.document().bridge.record.assigned());

    SetupRequest save;
    save.kind = SetupRequest::Kind::SaveControls;
    save.controls = ControlsFields::of(rt.document().bridge);
    save.controls.record.aux = 2;
    save.controls.record.range = Range{1600, 2100};
    TEST_ASSERT_TRUE(applySetupRequest(rt, save).ok());
    TEST_ASSERT_FALSE_MESSAGE(rt.document().bridge.cameraFunction, "Save Changes turned the camera function back on");
    TEST_ASSERT_FALSE_MESSAGE(rt.document().bridge.osdSend, "Save Changes turned OSD sending back on");
    TEST_ASSERT_EQUAL_STRING("Quad 7", rt.document().bridge.setupSsid);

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
    r.controls.record.range = Range{2100, 1600};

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

    TEST_ASSERT_TRUE(f.set("name2", "12345678901234567890"));
    TEST_ASSERT_FALSE(f.set("name2", "123456789012345678901"));
    TEST_ASSERT_EQUAL_STRING("12345678901234567890", f.fields().slots[1].cameraName);
    TEST_ASSERT_FALSE(f.set("name2", "tab\there"));
    TEST_ASSERT_FALSE_MESSAGE(f.complete(), "a row with only a name completed the form");

    TEST_ASSERT_FALSE(f.set("osd2", "abcde"));
    TEST_ASSERT_FALSE(f.set("rank2", "9"));
    TEST_ASSERT_FALSE(f.set("rank2", "12"));
    TEST_ASSERT_FALSE(f.set("name9", "x"));
    TEST_ASSERT_FALSE(f.set("name", "x"));
    TEST_ASSERT_FALSE(f.set("name1x", "x"));
    TEST_ASSERT_FALSE(f.set("record.aux", "2"));
}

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
    strcpy(bad.slots[1].osdName, "CAM1");
    TEST_ASSERT_TRUE(saveCameras(rt, bad).ok());
    TEST_ASSERT_EQUAL_STRING("CAM1", rt.document().cameras[1].osdName);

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

    CamerasFields ghost;
    ghost.slots[4].present = true;
    strcpy(ghost.slots[4].osdName, "GHST");
    ghost.slots[4].priorityRank = 3;
    TEST_ASSERT_FALSE(saveCameras(rt, ghost).ok());
}

static void an_action_with_no_live_control_is_null_on_the_monitor()
{
    SetupSnapshot s = firstBoot();
    char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE_MESSAGE(has(buf, "\"monitor\":{\"record\":null,\"mode\":null,\"switchCamera\":null}"),
                             "an unconfigured bridge drew monitor rows it has no controls for");
}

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

    uint32_t again = 0;
    m.eventAgeMs = 0;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf, &again) > 0);
    TEST_ASSERT_NOT_EQUAL(before, again);
    m.eventAgeMs = 440;

    s.sample.values[0]++;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf, &moved) > 0);
    TEST_ASSERT_NOT_EQUAL(before, moved);
}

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
    TEST_ASSERT_TRUE_MESSAGE(
        has(buf, "\"event\":{\"kind\":\"Region\",\"region\":\"Photo\",\"ageMs\":240,\"sent\":false}"),
        "the last event did not reach the page with its age and its undelivered mark");

    m.pressSent = true;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_TRUE_MESSAGE(
        has(buf, "\"event\":{\"kind\":\"Region\",\"region\":\"Photo\",\"ageMs\":240,\"sent\":true}"),
        "a delivered press did not reach the page marked as one");
}

static void the_gatherer_carries_whether_a_press_was_delivered()
{
    ControlEventRecord events[kControlActions];
    events[(uint8_t)ControlAction::Record].ev = ControlEvent(ControlEventKind::Press);
    events[(uint8_t)ControlAction::Record].atMs = 900;
    events[(uint8_t)ControlAction::Record].sent = true;
    events[(uint8_t)ControlAction::Mode].ev = ControlEvent(ControlEventKind::Press);
    events[(uint8_t)ControlAction::Mode].atMs = 900;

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
    b.mode.range = Range{111, 222};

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

    events[(uint8_t)ControlAction::Record].ev = ControlEvent(ControlEventKind::Press);
    events[(uint8_t)ControlAction::Record].atMs = 800;
    src.now = 1250;
    const SetupSnapshot &s2 = g.gather(src, ConfigDocument(), PairSet(), Diagnostics());
    TEST_ASSERT_TRUE(s2.controls[(uint8_t)ControlAction::Record].haveEvent());
    TEST_ASSERT_EQUAL_UINT32(450u, s2.controls[(uint8_t)ControlAction::Record].eventAgeMs);
}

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

    s.update.expressLrs = true;
    s.update.restore = true;
    TEST_ASSERT_TRUE(writeUpdateJson(s.update, reply, sizeof reply) > 0);
    TEST_ASSERT_EQUAL_STRING(
        "{\"state\":\"Warning\",\"reason\":\"\",\"candidate\":\"rr2\",\"elrs\":true,\"restore\":true}", reply);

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
    RUN_TEST(a_json_window_writes_its_bytes_and_stops_at_its_end);
    RUN_TEST(a_full_window_has_the_document_s_bytes_whatever_follows_it);
    RUN_TEST(a_json_measure_writes_nothing_and_has_the_length_and_the_digest);
    RUN_TEST(a_snapshot_whose_clocks_alone_moved_keeps_its_digest);
    RUN_TEST(a_first_boot_snapshot_serialises_every_card);
    RUN_TEST(a_betaflight_version_is_written_as_its_release);
    RUN_TEST(no_entry_and_no_sample_are_null_and_empty_not_absent);
    RUN_TEST(the_active_camera_serialises_what_the_camera_reported);
    RUN_TEST(a_held_camera_that_has_reported_nothing_is_offline_and_connected);
    RUN_TEST(the_camera_list_serialises_in_priority_order_with_presence);
    RUN_TEST(the_pair_sheet_serialises_the_scan_and_the_bind);
    RUN_TEST(a_bond_id_round_trips_and_refuses_anything_else);
    RUN_TEST(a_refusal_is_named);
    RUN_TEST(a_maximal_snapshot_fits_the_bound);
    RUN_TEST(a_section_left_out_is_absent_and_the_rest_unchanged);
    RUN_TEST(windows_of_any_size_join_into_the_document);
    RUN_TEST(a_measure_writes_nothing_and_has_the_length_and_the_digest);
    RUN_TEST(the_gatherer_takes_the_host_s_highest_aux);
    RUN_TEST(the_gatherer_keeps_the_last_sample_and_its_age);
    RUN_TEST(no_identify_operation_is_null_not_absent);
    RUN_TEST(an_open_identify_names_its_action_state_and_both_bounds);
    RUN_TEST(the_two_identify_rejections_reach_the_page_apart);
    RUN_TEST(the_identify_action_decodes_by_name_and_refuses_the_rest);
    RUN_TEST(a_sample_between_gathers_leaves_the_snapshot_as_gathered);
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
