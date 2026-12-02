// The "Wake the camera only on Record" preference in the configuration:
// stored, defaulted off, carried by the Config tab's form and the Status JSON,
// and the schema step that makes a document written before it load the
// defaults once (no migration).

#include <string.h>
#include <unity.h>

#include "ConfigDefaults.h"
#include "SetupRequest.h"
#include "SnapshotCodec.h"
#include "SnapshotJson.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint32_t kGen = 5;

ConfigDocument withLazy(bool on)
{
    ConfigDocument d = ConfigDefaults::make(PairSet());
    d.bridge.lazyStart = on;
    return d;
}

} // namespace

void the_preference_is_off_by_default()
{
    TEST_ASSERT_FALSE(BridgeConfig().lazyStart);
    TEST_ASSERT_FALSE(ConfigDefaults::make(PairSet()).bridge.lazyStart);
    TEST_ASSERT_FALSE(ConfigFields().lazyStart);
}

void the_preference_survives_a_round_trip_both_ways()
{
    for (int on = 0; on <= 1; on++)
    {
        uint8_t buf[SnapshotCodec::kConfigBytes];
        const uint16_t n = SnapshotCodec::encodeConfig(withLazy(on != 0), kGen, buf, sizeof buf);
        TEST_ASSERT_EQUAL_UINT16(SnapshotCodec::kConfigBytes, n);
        ConfigDocument out;
        out.bridge.lazyStart = on == 0; // the opposite, so a skipped field fails
        TEST_ASSERT_TRUE(SnapshotCodec::decodeConfig(buf, n, out));
        TEST_ASSERT_EQUAL(on != 0, out.bridge.lazyStart);
    }
}

void the_field_does_not_disturb_its_neighbours()
{
    ConfigDocument in = withLazy(true);
    in.bridge.cameraFunction = false;
    strcpy(in.cameras[0].cameraName, "front");
    in.cameras[0].slot = 1;
    in.cameras[0].priorityRank = 1;
    uint8_t buf[SnapshotCodec::kConfigBytes];
    const uint16_t n = SnapshotCodec::encodeConfig(in, kGen, buf, sizeof buf);
    ConfigDocument out;
    TEST_ASSERT_TRUE(SnapshotCodec::decodeConfig(buf, n, out));
    TEST_ASSERT_FALSE(out.bridge.cameraFunction);
    TEST_ASSERT_TRUE(out.bridge.lazyStart);
    TEST_ASSERT_EQUAL_STRING("front", out.cameras[0].cameraName);
}

void the_document_is_written_at_schema_three()
{
    TEST_ASSERT_EQUAL_UINT16(3, kConfigSchema);
    uint8_t buf[SnapshotCodec::kConfigBytes];
    const uint16_t n = SnapshotCodec::encodeConfig(withLazy(true), kGen, buf, sizeof buf);
    SnapshotHeader h;
    TEST_ASSERT_TRUE(SnapshotCodec::peek(buf, n, kConfigMagic, h));
    TEST_ASSERT_EQUAL_UINT16(3, h.schema);
}

void a_schema_two_document_is_not_decoded_at_this_schema()
{
    // An intact blob, CRC recomputed, claiming the previous schema: decodeConfig
    // refuses it, and with no migration written the store loads the defaults.
    uint8_t buf[SnapshotCodec::kConfigBytes];
    const uint16_t n = SnapshotCodec::encodeConfig(withLazy(true), kGen, buf, sizeof buf);
    buf[4] = 2; // schema, little-endian, after the u32 magic
    buf[5] = 0;
    const uint32_t crc = snapshotCrc32(buf, (uint16_t)(n - kSnapshotCrcBytes));
    for (uint8_t i = 0; i < 4; i++)
        buf[n - kSnapshotCrcBytes + i] = (uint8_t)(crc >> (8 * i));
    SnapshotHeader h;
    TEST_ASSERT_TRUE(SnapshotCodec::peek(buf, n, kConfigMagic, h));
    TEST_ASSERT_EQUAL_UINT16(2, h.schema);
    ConfigDocument out;
    TEST_ASSERT_FALSE(SnapshotCodec::decodeConfig(buf, n, out));
}

void the_form_fields_carry_the_preference_both_ways()
{
    BridgeConfig b;
    b.lazyStart = true;
    ConfigFields f = ConfigFields::of(b);
    TEST_ASSERT_TRUE(f.lazyStart);
    BridgeConfig back;
    f.applyTo(back);
    TEST_ASSERT_TRUE(back.lazyStart);
    f.lazyStart = false;
    f.applyTo(back);
    TEST_ASSERT_FALSE(back.lazyStart);
}

void the_status_json_carries_the_stored_and_the_boot_value()
{
    SetupSnapshot s;
    s.bridge.lazyStart = true;
    s.lazyStartAtBoot = false;
    static char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"lazyStart\":{\"on\":true,\"atBoot\":false}"));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_preference_is_off_by_default);
    RUN_TEST(the_preference_survives_a_round_trip_both_ways);
    RUN_TEST(the_field_does_not_disturb_its_neighbours);
    RUN_TEST(the_document_is_written_at_schema_three);
    RUN_TEST(a_schema_two_document_is_not_decoded_at_this_schema);
    RUN_TEST(the_form_fields_carry_the_preference_both_ways);
    RUN_TEST(the_status_json_carries_the_stored_and_the_boot_value);
    return UNITY_END();
}
