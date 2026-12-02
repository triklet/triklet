// Open GoPro BLE byte layer. The vectors are the SDK's own
// (demos/kotlin/.../bleByteData.kt, spec commit 616bfb8), so a change to an
// encoder or a parser that drifts from the wire fails here rather than on the
// bench.

#include <string.h>

#include <unity.h>

#include "CameraProfile.h"
#include "GoProProtocol.h"

void setUp() {}
void tearDown() {}

namespace
{

// A sink that records every (id, value) triplet a status walk delivers.
struct Collected
{
    static const uint8_t kMax = 8;
    uint8_t count;
    uint8_t id[kMax];
    uint32_t value[kMax];
    uint8_t len[kMax];
};

void collect(void *ctx, uint8_t id, const uint8_t *value, uint8_t len)
{
    Collected *c = (Collected *)ctx;
    if (c->count >= Collected::kMax)
        return;
    c->id[c->count] = id;
    c->value[c->count] = goproReadUint(value, len);
    c->len[c->count] = len;
    c->count++;
}

} // namespace

// ---- command builders match the tutorial's bytes ----------------------------

static void set_shutter_is_a_three_byte_command_framed_general()
{
    uint8_t out[8];
    // The Python tutorial writes bytes([3,1,1,1]) to start the shutter.
    const uint8_t on[] = {0x03, 0x01, 0x01, 0x01};
    TEST_ASSERT_EQUAL_UINT8(4, goproBuildSetShutter(true, out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY(on, out, 4);

    const uint8_t off[] = {0x03, 0x01, 0x01, 0x00};
    TEST_ASSERT_EQUAL_UINT8(4, goproBuildSetShutter(false, out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY(off, out, 4);
}

static void the_other_commands_match_their_documented_bytes()
{
    uint8_t out[8];

    // Load the video preset group (1000 == 0x03E8): tutorial bytes.
    const uint8_t group[] = {0x04, 0x3E, 0x02, 0x03, 0xE8};
    TEST_ASSERT_EQUAL_UINT8(5, goproBuildLoadPresetGroup(kGoProPresetGroupVideo, out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY(group, out, 5);

    // Keep alive: setting 0x5B, value 0x42.
    const uint8_t keep[] = {0x03, 0x5B, 0x01, 0x42};
    TEST_ASSERT_EQUAL_UINT8(4, goproBuildKeepAlive(out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY(keep, out, 4);

    // General Sub Mode: setting 239, value the flat mode (19 burst), as the
    // MISSION 1 Pro acked it.
    const uint8_t sub[] = {0x03, 0xEF, 0x01, 0x13};
    TEST_ASSERT_EQUAL_UINT8(4, goproBuildSetSubMode((uint8_t)kGoProFlatPhotoBurst, out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY(sub, out, 4);

    // Get hardware info: command 0x3C, no parameters.
    const uint8_t hw[] = {0x01, 0x3C};
    TEST_ASSERT_EQUAL_UINT8(2, goproBuildGetHardwareInfo(out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY(hw, out, 2);

    // Register for status updates, one id: query 0x53 then the id.
    const uint8_t ids[] = {kGoProStatusEncoding};
    const uint8_t reg[] = {0x02, 0x53, 0x0A};
    TEST_ASSERT_EQUAL_UINT8(3, goproBuildRegisterStatuses(ids, 1, out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY(reg, out, 3);

    // Get status values, the freshness poll, same ids: query 0x13 then the id.
    const uint8_t get[] = {0x02, 0x13, 0x0A};
    TEST_ASSERT_EQUAL_UINT8(3, goproBuildGetStatuses(ids, 1, out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY(get, out, 3);
}

static void a_command_that_would_not_fit_a_general_packet_is_refused()
{
    uint8_t out[4];
    const uint8_t ids[] = {kGoProStatusEncoding};
    TEST_ASSERT_EQUAL_UINT8(0, goproBuildRegisterStatuses(ids, 1, out, 2)); // cap short
    uint8_t big[64];
    TEST_ASSERT_EQUAL_UINT8(0, goproFrameGeneral(big, 20, out, sizeof out)); // > 19 payload
}

// ---- responses and status pushes --------------------------------------------

static void a_command_response_reads_its_id_and_status()
{
    GoProCommandResponse r;
    const uint8_t ok[] = {0x01, 0x00}; // shutter, success
    TEST_ASSERT_TRUE(goproParseCommandResponse(ok, sizeof ok, r));
    TEST_ASSERT_EQUAL_UINT8(0x01, r.id);
    TEST_ASSERT_TRUE(r.ok());

    const uint8_t bad[] = {0x3E, 0x02}; // load preset group, invalid param
    TEST_ASSERT_TRUE(goproParseCommandResponse(bad, sizeof bad, r));
    TEST_ASSERT_FALSE(r.ok());

    const uint8_t truncated[] = {0x01};
    TEST_ASSERT_FALSE(goproParseCommandResponse(truncated, 1, r));
}

static void an_encoding_notification_reassembles_and_parses()
{
    // isEncodingNotificationMessage from the SDK: general packet, query push
    // 0x93, status 0, status id 10 (Encoding) length 1 value 1.
    const uint8_t pkt[] = {0x05, 0x93, 0x00, 0x0A, 0x01, 0x01};
    GoProReassembler ra;
    TEST_ASSERT_TRUE(ra.feed(pkt, sizeof pkt));
    TEST_ASSERT_TRUE(ra.complete());
    TEST_ASSERT_EQUAL_UINT16(5, ra.length());

    Collected c = {};
    TEST_ASSERT_TRUE(goproParseStatusValues(ra.payload(), ra.length(), collect, &c));
    TEST_ASSERT_EQUAL_UINT8(1, c.count);
    TEST_ASSERT_EQUAL_UINT8(kGoProStatusEncoding, c.id[0]);
    TEST_ASSERT_EQUAL_UINT32(1, c.value[0]);
}

static void a_register_response_carries_the_initial_values()
{
    // registerEncodingResponseMessage: 0x53 register response, status 0, the
    // current value of status 10. The initial response is a status walk too.
    const uint8_t pkt[] = {0x05, 0x53, 0x00, 0x0A, 0x01, 0x01};
    GoProReassembler ra;
    ra.feed(pkt, sizeof pkt);
    Collected c = {};
    TEST_ASSERT_TRUE(goproParseStatusValues(ra.payload(), ra.length(), collect, &c));
    TEST_ASSERT_EQUAL_UINT8(1, c.count);
    TEST_ASSERT_EQUAL_UINT8(kGoProStatusEncoding, c.id[0]);
}

static void a_multi_triplet_response_walks_every_field()
{
    // getMultipleSettingsResponsePayload: three triplets in one payload.
    const uint8_t payload[] = {0x12, 0x00, 0x02, 0x01, 0x09, 0x03, 0x01, 0x00, 0x79, 0x01, 0x00};
    Collected c = {};
    TEST_ASSERT_TRUE(goproParseStatusValues(payload, sizeof payload, collect, &c));
    TEST_ASSERT_EQUAL_UINT8(3, c.count);
    TEST_ASSERT_EQUAL_UINT8(0x02, c.id[0]);
    TEST_ASSERT_EQUAL_UINT32(0x09, c.value[0]);
    TEST_ASSERT_EQUAL_UINT8(0x79, c.id[2]);
}

static void a_four_byte_value_reads_big_endian()
{
    // getScheduledCaptureResponseMessage: status id 0xA8, 4-byte value 0x0C8B.
    const uint8_t pkt[] = {0x08, 0x12, 0x00, 0xA8, 0x04, 0x00, 0x00, 0x0C, 0x8B};
    GoProReassembler ra;
    ra.feed(pkt, sizeof pkt);
    Collected c = {};
    TEST_ASSERT_TRUE(goproParseStatusValues(ra.payload(), ra.length(), collect, &c));
    TEST_ASSERT_EQUAL_UINT8(1, c.count);
    TEST_ASSERT_EQUAL_UINT8(4, c.len[0]);
    TEST_ASSERT_EQUAL_UINT32(3211, c.value[0]); // 0x00000C8B
}

static void a_refused_query_delivers_nothing_but_is_well_formed()
{
    const uint8_t payload[] = {0x13, 0x01}; // status 1: error
    Collected c = {};
    TEST_ASSERT_TRUE(goproParseStatusValues(payload, sizeof payload, collect, &c));
    TEST_ASSERT_EQUAL_UINT8(0, c.count);
}

static void a_triplet_running_past_the_payload_is_rejected()
{
    const uint8_t payload[] = {0x13, 0x00, 0x0A, 0x04, 0x01}; // len 4, one byte
    Collected c = {};
    TEST_ASSERT_FALSE(goproParseStatusValues(payload, sizeof payload, collect, &c));
}

// ---- reassembly across packets ---------------------------------------------

static void a_long_message_reassembles_across_a_continuation_packet()
{
    // A 22-byte payload does not fit one general packet: a start packet of 19
    // payload bytes, then a continuation (counter 0) with the last 3.
    uint8_t payload[22];
    for (uint8_t i = 0; i < 22; i++)
        payload[i] = (uint8_t)(0x10 + i);

    uint8_t start[20];
    start[0] = 22; // general header, declared length 22
    memcpy(start + 1, payload, 19);
    uint8_t cont[4];
    cont[0] = 0x80; // continuation, counter 0
    memcpy(cont + 1, payload + 19, 3);

    GoProReassembler ra;
    TEST_ASSERT_TRUE(ra.feed(start, sizeof start));
    TEST_ASSERT_FALSE(ra.complete());
    TEST_ASSERT_TRUE(ra.feed(cont, sizeof cont));
    TEST_ASSERT_TRUE(ra.complete());
    TEST_ASSERT_EQUAL_UINT16(22, ra.length());
    TEST_ASSERT_EQUAL_MEMORY(payload, ra.payload(), 22);
}

static void a_continuation_with_the_wrong_counter_resets()
{
    uint8_t start[20];
    start[0] = 22;
    memset(start + 1, 0xAB, 19);
    uint8_t cont[4] = {0x81, 1, 2, 3}; // counter 1, expected 0

    GoProReassembler ra;
    TEST_ASSERT_TRUE(ra.feed(start, sizeof start));
    TEST_ASSERT_FALSE(ra.feed(cont, sizeof cont));
    TEST_ASSERT_FALSE(ra.complete());
}

// ---- the advertisement ------------------------------------------------------

static void a_gopro_manufacturer_field_classifies_and_reads_awake()
{
    // The manufacturer field body from the SDK's advertisementData: company id
    // 0xF202, schema 2, status byte 0x01 (awake).
    const uint8_t md[] = {0xF2, 0x02, 0x02, 0x01, 0x38, 0x33, 0x00,
                          0xB3, 0xFE, 0x2A, 0x79, 0xDC, 0xEB, 0x0F};
    TEST_ASSERT_TRUE(goproClassifyManufacturer(md, sizeof md));
    bool awake = false;
    TEST_ASSERT_TRUE(goproAdvertisedAwake(md, sizeof md, awake));
    TEST_ASSERT_TRUE(awake);

    uint8_t asleep[sizeof md];
    memcpy(asleep, md, sizeof md);
    asleep[3] = 0x00;
    TEST_ASSERT_TRUE(goproAdvertisedAwake(asleep, sizeof asleep, awake));
    TEST_ASSERT_FALSE(awake);
}

static void a_non_gopro_manufacturer_field_is_not_classified()
{
    // The Osmo Nano's company id is 0x08AA, not 0xF202 (spike07's finding).
    const uint8_t nano[] = {0xAA, 0x08, 0x19, 0x00, 0x40};
    TEST_ASSERT_FALSE(goproClassifyManufacturer(nano, sizeof nano));
    bool awake;
    TEST_ASSERT_FALSE(goproAdvertisedAwake(nano, sizeof nano, awake));
}

// The model number after schema and status, in the two schemas a
// run has read; another schema's layout is not known, so it names nothing.
static void the_advertisement_names_the_model_in_a_known_schema()
{
    const uint8_t hero12[] = {0xF2, 0x02, 0x02, 0x01, 0x3E, 0x23};
    const uint8_t mission[] = {0xF2, 0x02, 0x03, 0x03, 0x45, 0xE3};
    uint32_t id = 0;
    TEST_ASSERT_TRUE(goproAdvertisedModel(hero12, sizeof hero12, id));
    TEST_ASSERT_EQUAL_UINT32(62, id);
    TEST_ASSERT_TRUE(goproAdvertisedModel(mission, sizeof mission, id));
    TEST_ASSERT_EQUAL_UINT32(69, id);

    const uint8_t schema4[] = {0xF2, 0x02, 0x04, 0x01, 0x3E, 0x23};
    TEST_ASSERT_FALSE(goproAdvertisedModel(schema4, sizeof schema4, id));
    TEST_ASSERT_FALSE(goproAdvertisedModel(hero12, 4, id));
    const uint8_t nano[] = {0xAA, 0x08, 0x19, 0x00, 0x40};
    TEST_ASSERT_FALSE(goproAdvertisedModel(nano, sizeof nano, id));
}

// ---- Photo and Burst: the Photo group's presets -----------------

namespace
{

// A protobuf writer just big enough to build NotifyPresetStatus the way the
// HERO12 sent it on 2026-09-22: three groups, the Photo group's presets in the
// order single (65536, flat 16), burst (65538, flat 19), night (65539, flat 18),
// each with a title and the flags the camera fills in, so the message runs to
// the several hundred bytes that needed the 13-bit header.
struct Pb
{
    uint8_t b[1200];
    uint16_t n = 0;

    void varint(uint64_t v)
    {
        do
        {
            uint8_t x = (uint8_t)(v & 0x7F);
            v >>= 7;
            b[n++] = (uint8_t)(x | (v ? 0x80 : 0));
        } while (v);
    }
    void field(uint32_t num, uint64_t v)
    {
        varint((uint64_t)num << 3);
        varint(v);
    }
    void bytes(uint32_t num, const uint8_t *d, uint16_t len)
    {
        varint(((uint64_t)num << 3) | 2);
        varint(len);
        memcpy(b + n, d, len);
        n = (uint16_t)(n + len);
    }
    void sub(uint32_t num, const Pb &m) { bytes(num, m.b, m.n); }
};

Pb preset(uint32_t id, uint32_t flat, uint32_t title, bool user = false)
{
    Pb p;
    p.field(1, id);
    p.field(2, flat);
    p.field(3, title);
    p.field(4, 0);
    p.field(5, user ? 1 : 0);
    // Setting-array entries the reply carries per preset, skipped unread.
    for (uint32_t s = 0; s < 6; s++)
    {
        Pb setting;
        setting.field(1, 2 + s);
        setting.field(2, s * 7);
        setting.field(3, 1);
        p.sub(6, setting);
    }
    p.field(9, 1);
    p.field(11, 1);
    return p;
}

Pb heroPresetStatus(bool withBurst = true)
{
    Pb msg;
    Pb video;
    video.field(1, 1000);
    video.sub(2, preset(0, 12, 0));
    video.sub(2, preset(1, 27, 1));
    video.field(3, 1);
    msg.sub(1, video);

    Pb photo;
    photo.field(1, 1001);
    photo.sub(2, preset(65536, 16, 13));
    if (withBurst)
        photo.sub(2, preset(65538, 19, 14));
    photo.sub(2, preset(65539, 18, 15));
    photo.sub(2, preset(65600, 16, 40, /*user=*/true)); // a user-defined single, listed after
    photo.field(3, 1);
    msg.sub(1, photo);

    Pb lapse;
    lapse.field(1, 1002);
    for (uint32_t i = 0; i < 6; i++)
        lapse.sub(2, preset(131072 + i, 20 + i, 20 + i));
    msg.sub(1, lapse);
    return msg;
}

} // namespace

static void load_preset_carries_the_id_big_endian()
{
    // The frame the bench sent to load the burst preset: 06:40:04:00:01:00:02.
    uint8_t out[16];
    const uint8_t n = goproBuildLoadPreset(65538, out, sizeof out);
    const uint8_t expected[] = {0x06, 0x40, 0x04, 0x00, 0x01, 0x00, 0x02};
    TEST_ASSERT_EQUAL_UINT8(sizeof expected, n);
    TEST_ASSERT_EQUAL_MEMORY(expected, out, sizeof expected);
}

static void get_preset_status_is_the_request_the_probe_sent()
{
    uint8_t out[16];
    const uint8_t n = goproBuildGetPresetStatus(out, sizeof out);
    const uint8_t expected[] = {0x06, 0xF5, 0x72, 0x18, 0x01, 0x20, 0x01};
    TEST_ASSERT_EQUAL_UINT8(sizeof expected, n);
    TEST_ASSERT_EQUAL_MEMORY(expected, out, sizeof expected);
}

static void a_preset_status_reply_reassembles_and_names_single_and_burst()
{
    // The reply as the camera sends it: [F5 F2] + the protobuf, a 13-bit start
    // packet and enough continuations for the counter to wrap past 0xF.
    const Pb msg = heroPresetStatus();
    uint8_t reply[1200];
    reply[0] = kGoProFeatureQuery;
    reply[1] = kGoProActionPresetStatus;
    memcpy(reply + 2, msg.b, msg.n);
    const uint16_t total = (uint16_t)(msg.n + 2);
    TEST_ASSERT_TRUE_MESSAGE(total > 128 && total <= GoProReassembler::kMaxPayload,
                             "the fixture is not the size the reassembler had to grow for");

    GoProReassembler ra;
    uint8_t pkt[20];
    pkt[0] = (uint8_t)(0x20 | (total >> 8));
    pkt[1] = (uint8_t)(total & 0xFF);
    uint16_t sent = (uint16_t)(total < 18 ? total : 18);
    memcpy(pkt + 2, reply, sent);
    TEST_ASSERT_TRUE(ra.feed(pkt, (uint8_t)(2 + sent)));
    uint8_t counter = 0, packets = 1;
    while (sent < total)
    {
        const uint16_t chunk = (uint16_t)((total - sent) < 19 ? (total - sent) : 19);
        pkt[0] = (uint8_t)(0x80 | counter);
        memcpy(pkt + 1, reply + sent, chunk);
        TEST_ASSERT_TRUE(ra.feed(pkt, (uint8_t)(1 + chunk)));
        sent = (uint16_t)(sent + chunk);
        counter = (uint8_t)((counter + 1) & 0x0F);
        packets++;
    }
    TEST_ASSERT_TRUE_MESSAGE(packets > 17, "the counter never wrapped");
    TEST_ASSERT_TRUE(ra.complete());
    TEST_ASSERT_EQUAL_UINT16(total, ra.length());

    GoProPhotoPresets p;
    TEST_ASSERT_TRUE(goproFindPhotoPresets(ra.payload() + 2, (uint16_t)(ra.length() - 2), p));
    TEST_ASSERT_TRUE(p.haveSingle);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(65536, p.single, "the factory single preset was not the one found");
    TEST_ASSERT_TRUE(p.haveBurst);
    TEST_ASSERT_EQUAL_UINT32(65538, p.burst);
}

static void a_reply_without_a_burst_preset_says_so()
{
    const Pb msg = heroPresetStatus(false);
    GoProPhotoPresets p;
    TEST_ASSERT_TRUE(goproFindPhotoPresets(msg.b, msg.n, p));
    TEST_ASSERT_TRUE(p.haveSingle);
    TEST_ASSERT_FALSE(p.haveBurst);
}

static void a_malformed_reply_yields_nothing()
{
    const Pb msg = heroPresetStatus();
    GoProPhotoPresets p;
    p.haveBurst = true;
    p.burst = 7;

    // Truncated inside a length-delimited field.
    TEST_ASSERT_FALSE(goproFindPhotoPresets(msg.b, (uint16_t)(msg.n - 5), p));
    // A wire type protobuf does not have.
    const uint8_t bad[] = {0x0B, 0x00}; // field 1, wire type 3
    TEST_ASSERT_FALSE(goproFindPhotoPresets(bad, sizeof bad, p));
    // A varint that never ends.
    const uint8_t endless[] = {0x08, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01};
    TEST_ASSERT_FALSE(goproFindPhotoPresets(endless, sizeof endless, p));

    TEST_ASSERT_TRUE_MESSAGE(p.haveBurst && p.burst == 7, "a refused reply changed the answer");
}

static void a_reply_longer_than_the_bound_is_refused()
{
    const uint16_t over = (uint16_t)(GoProReassembler::kMaxPayload + 1);
    const uint8_t pkt[] = {(uint8_t)(0x20 | (over >> 8)), (uint8_t)(over & 0xFF), 0x00};
    GoProReassembler ra;
    TEST_ASSERT_FALSE(ra.feed(pkt, sizeof pkt));
    TEST_ASSERT_FALSE(ra.complete());
}

static void the_flat_modes_map_to_the_three_canonical_modes_and_other()
{
    TEST_ASSERT_EQUAL(CameraMode::Video, goproFlatModeToCameraMode(12));
    TEST_ASSERT_EQUAL(CameraMode::Photo, goproFlatModeToCameraMode(16));
    TEST_ASSERT_EQUAL(CameraMode::Photo, goproFlatModeToCameraMode(17));
    TEST_ASSERT_EQUAL(CameraMode::Photo, goproFlatModeToCameraMode(18));
    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Burst, goproFlatModeToCameraMode(19),
                              "the burst preset is Burst, not Other");
    TEST_ASSERT_EQUAL(CameraMode::Other, goproFlatModeToCameraMode(27)); // Slo-Mo
    TEST_ASSERT_EQUAL(CameraMode::Other, goproFlatModeToCameraMode(24)); // a timelapse
    TEST_ASSERT_EQUAL(CameraMode::Other, goproFlatModeToCameraMode(0));
}

// The MISSION 1 Pro reaches Photo and Burst by sub mode; every other model,
// the HEROs and one this release does not list, by its presets.
void only_the_mission_selects_by_sub_mode()
{
    for (uint8_t v = 0; v < kCameraModelRows; v++)
    {
        const CameraModel m = static_cast<CameraModel>(v);
        TEST_ASSERT_EQUAL(m == CameraModel::Mission1Pro, goproSelectsBySubMode(m));
    }
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(set_shutter_is_a_three_byte_command_framed_general);
    RUN_TEST(the_other_commands_match_their_documented_bytes);
    RUN_TEST(a_command_that_would_not_fit_a_general_packet_is_refused);
    RUN_TEST(a_command_response_reads_its_id_and_status);
    RUN_TEST(an_encoding_notification_reassembles_and_parses);
    RUN_TEST(a_register_response_carries_the_initial_values);
    RUN_TEST(a_multi_triplet_response_walks_every_field);
    RUN_TEST(a_four_byte_value_reads_big_endian);
    RUN_TEST(a_refused_query_delivers_nothing_but_is_well_formed);
    RUN_TEST(a_triplet_running_past_the_payload_is_rejected);
    RUN_TEST(a_long_message_reassembles_across_a_continuation_packet);
    RUN_TEST(a_continuation_with_the_wrong_counter_resets);
    RUN_TEST(a_gopro_manufacturer_field_classifies_and_reads_awake);
    RUN_TEST(a_non_gopro_manufacturer_field_is_not_classified);
    RUN_TEST(the_advertisement_names_the_model_in_a_known_schema);
    RUN_TEST(load_preset_carries_the_id_big_endian);
    RUN_TEST(get_preset_status_is_the_request_the_probe_sent);
    RUN_TEST(a_preset_status_reply_reassembles_and_names_single_and_burst);
    RUN_TEST(a_reply_without_a_burst_preset_says_so);
    RUN_TEST(a_malformed_reply_yields_nothing);
    RUN_TEST(a_reply_longer_than_the_bound_is_refused);
    RUN_TEST(the_flat_modes_map_to_the_three_canonical_modes_and_other);
    RUN_TEST(only_the_mission_selects_by_sub_mode);
    return UNITY_END();
}
