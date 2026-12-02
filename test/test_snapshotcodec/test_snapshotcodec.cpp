// SnapshotCodec's snapshot format: the header, the CRC, and what each refuses.

#include <string.h>
#include <unity.h>

#include "SnapshotCodec.h"

void setUp() {}
void tearDown() {}

namespace
{

// Not 1, so nothing leans on the first generation being the identity.
const uint32_t kGen = 7;

PairSet twoPairedCameras()
{
    PairSet s;
    s.records[0].slot = 1;
    s.records[0].model = CameraModel::GoPro;
    s.records[0].bondLen = kCameraBondBytes;
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
        s.records[0].bond[i] = (uint8_t)(0xA0 + i);
    s.records[3].slot = 4;
    s.records[3].model = CameraModel::OsmoNano;
    s.records[3].bondLen = 6;
    for (uint8_t i = 0; i < 6; i++)
        s.records[3].bond[i] = (uint8_t)(i + 1);
    return s;
}

ConfigDocument aConfiguredDocument()
{
    ConfigDocument d;
    d.bridge.enabledModes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo));
    d.bridge.osdSend = false;
    d.bridge.cameraFunction = false;
    d.bridge.record.kind = ControlKind::Switch;
    d.bridge.record.aux = 3;
    d.bridge.record.range = {1700, 2100};
    d.bridge.mode.kind = ControlKind::Selector;
    d.bridge.mode.aux = 5;
    d.bridge.mode.boundaryUs = 1500;
    d.bridge.mode.cycleLow = false;
    d.bridge.mode.boundary2Us = 1810;
    strcpy(d.bridge.setupSsid, "a name with spaces");
    d.cameras[0].slot = 1;
    d.cameras[0].priorityRank = 1;
    strcpy(d.cameras[0].cameraName, "the front camera");
    strcpy(d.cameras[0].osdName, "CAM1");
    return d;
}

} // namespace

void a_pair_set_survives_a_round_trip()
{
    uint8_t buf[SnapshotCodec::kPairBytes];
    const PairSet in = twoPairedCameras();
    const uint16_t n = SnapshotCodec::encodePair(in, kGen, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_UINT16(SnapshotCodec::kPairBytes, n);

    PairSet out;
    TEST_ASSERT_TRUE(SnapshotCodec::decodePair(buf, n, out));
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        TEST_ASSERT_EQUAL_UINT8(in.records[i].slot, out.records[i].slot);
        TEST_ASSERT_EQUAL_UINT8((uint8_t)in.records[i].model, (uint8_t)out.records[i].model);
        TEST_ASSERT_EQUAL_UINT8(in.records[i].bondLen, out.records[i].bondLen);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(in.records[i].bond, out.records[i].bond, kCameraBondBytes);
    }
}

void a_configuration_survives_a_round_trip()
{
    uint8_t buf[SnapshotCodec::kConfigBytes];
    const ConfigDocument in = aConfiguredDocument();
    const uint16_t n = SnapshotCodec::encodeConfig(in, kGen, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_UINT16(SnapshotCodec::kConfigBytes, n);

    ConfigDocument out;
    TEST_ASSERT_TRUE(SnapshotCodec::decodeConfig(buf, n, out));
    TEST_ASSERT_EQUAL_UINT16(in.bridge.enabledModes, out.bridge.enabledModes);
    TEST_ASSERT_FALSE(out.bridge.osdSend);
    TEST_ASSERT_EQUAL((int)ControlKind::Switch, (int)out.bridge.record.kind);
    TEST_ASSERT_EQUAL_UINT8(3, out.bridge.record.aux);
    TEST_ASSERT_EQUAL_UINT16(1700, out.bridge.record.range.min);
    TEST_ASSERT_EQUAL_UINT16(2100, out.bridge.record.range.max);
    TEST_ASSERT_EQUAL((int)ControlKind::Selector, (int)out.bridge.mode.kind);
    TEST_ASSERT_EQUAL_UINT16(1500, out.bridge.mode.boundaryUs);
    TEST_ASSERT_FALSE(out.bridge.mode.cycleLow);
    TEST_ASSERT_EQUAL_UINT16(1810, out.bridge.mode.boundary2Us);
    TEST_ASSERT_EQUAL_STRING("a name with spaces", out.bridge.setupSsid);
    TEST_ASSERT_FALSE(out.bridge.cameraFunction);
    TEST_ASSERT_EQUAL_STRING("the front camera", out.cameras[0].cameraName);
    TEST_ASSERT_EQUAL_STRING("CAM1", out.cameras[0].osdName);
    TEST_ASSERT_EQUAL_UINT8(1, out.cameras[0].priorityRank);
}

void the_header_carries_the_generation_and_the_schema()
{
    uint8_t buf[SnapshotCodec::kConfigBytes];
    const uint16_t n = SnapshotCodec::encodeConfig(aConfiguredDocument(), 4242, buf, sizeof(buf));
    SnapshotHeader h;
    TEST_ASSERT_TRUE(SnapshotCodec::peek(buf, n, kConfigMagic, h));
    TEST_ASSERT_EQUAL_UINT32(4242, h.generation);
    TEST_ASSERT_EQUAL_UINT16(kConfigSchema, h.schema);
}

void a_flipped_byte_anywhere_fails_the_crc()
{
    uint8_t buf[SnapshotCodec::kConfigBytes];
    const uint16_t n = SnapshotCodec::encodeConfig(aConfiguredDocument(), kGen, buf, sizeof(buf));

    // Every byte, header and payload alike: the CRC covers everything before it.
    for (uint16_t i = 0; i < n - kSnapshotCrcBytes; i++)
    {
        uint8_t copy[SnapshotCodec::kConfigBytes];
        memcpy(copy, buf, n);
        copy[i] = (uint8_t)(copy[i] ^ 0x01u);
        ConfigDocument out;
        TEST_ASSERT_FALSE_MESSAGE(SnapshotCodec::decodeConfig(copy, n, out),
                                  "a flipped byte decoded");
    }
}

void a_blob_of_the_wrong_document_is_refused()
{
    uint8_t buf[SnapshotCodec::kPairBytes];
    const uint16_t n = SnapshotCodec::encodePair(twoPairedCameras(), kGen, buf, sizeof(buf));
    SnapshotHeader h;
    TEST_ASSERT_FALSE(SnapshotCodec::peek(buf, n, kConfigMagic, h));
    TEST_ASSERT_TRUE(SnapshotCodec::peek(buf, n, kPairMagic, h));
}

void a_truncated_blob_is_refused_before_anything_is_read()
{
    uint8_t buf[SnapshotCodec::kPairBytes];
    const uint16_t n = SnapshotCodec::encodePair(twoPairedCameras(), kGen, buf, sizeof(buf));
    PairSet out;
    for (uint16_t len = 0; len < n; len++)
    {
        TEST_ASSERT_FALSE_MESSAGE(SnapshotCodec::decodePair(buf, len, out), "a short blob decoded");
    }
}

void a_length_that_disagrees_with_the_blob_is_refused()
{
    uint8_t buf[SnapshotCodec::kPairBytes];
    SnapshotCodec::encodePair(twoPairedCameras(), kGen, buf, sizeof(buf));
    // The claimed payload length is the fourth field; shrinking it would leave
    // room for a second document to hide behind the first.
    buf[10] = (uint8_t)(buf[10] - 1u);
    SnapshotHeader h;
    TEST_ASSERT_FALSE(SnapshotCodec::peek(buf, SnapshotCodec::kPairBytes, kPairMagic, h));
}

void encoding_refuses_a_buffer_it_would_overrun()
{
    uint8_t buf[SnapshotCodec::kConfigBytes];
    TEST_ASSERT_EQUAL_UINT16(0, SnapshotCodec::encodePair(twoPairedCameras(), kGen, buf,
                                                          SnapshotCodec::kPairBytes - 1));
    TEST_ASSERT_EQUAL_UINT16(0, SnapshotCodec::encodeConfig(aConfiguredDocument(), kGen, buf,
                                                            SnapshotCodec::kConfigBytes - 1));
    TEST_ASSERT_EQUAL_UINT16(0, SnapshotCodec::encodePair(twoPairedCameras(), kGen, nullptr, 999));
}

void a_name_that_fills_its_field_still_decodes_terminated()
{
    ConfigDocument in = aConfiguredDocument();
    for (uint8_t i = 0; i < kCameraNameChars; i++)
        in.cameras[0].cameraName[i] = 'X';
    in.cameras[0].cameraName[kCameraNameChars] = 0;

    uint8_t buf[SnapshotCodec::kConfigBytes];
    const uint16_t n = SnapshotCodec::encodeConfig(in, kGen, buf, sizeof(buf));
    ConfigDocument out;
    TEST_ASSERT_TRUE(SnapshotCodec::decodeConfig(buf, n, out));
    TEST_ASSERT_EQUAL_UINT32(kCameraNameChars, (uint32_t)strlen(out.cameras[0].cameraName));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_pair_set_survives_a_round_trip);
    RUN_TEST(a_configuration_survives_a_round_trip);
    RUN_TEST(the_header_carries_the_generation_and_the_schema);
    RUN_TEST(a_flipped_byte_anywhere_fails_the_crc);
    RUN_TEST(a_blob_of_the_wrong_document_is_refused);
    RUN_TEST(a_truncated_blob_is_refused_before_anything_is_read);
    RUN_TEST(a_length_that_disagrees_with_the_blob_is_refused);
    RUN_TEST(encoding_refuses_a_buffer_it_would_overrun);
    RUN_TEST(a_name_that_fills_its_field_still_decodes_terminated);
    return UNITY_END();
}
