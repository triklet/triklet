// The DJI manufacturer-data layout over recorded advertisements: the Osmo
// Nano's scan response and the Osmo Action 6's (from the 2026-10-25 probe),
// each as NimBLE presents it, the company id first. Then the one identity
// rule every DJI driver answers with, and the DUML frame length an R-SDK link
// steps over.

#include <stdint.h>
#include <unity.h>

#include "CameraAdvert.h"
#include "CameraDriver.h"
#include "DjiAdvert.h"

void setUp() {}
void tearDown() {}

static const uint8_t kNano[] = {0xaa, 0x08, 0x19, 0x00, 0x40, 0x88, 0x29, 0x85, 0xa5, 0xb0, 0xbb, 0x02};
static const uint8_t kAction6[] = {0xaa, 0x08, 0x18, 0x00, 0xfa, 0x88, 0x29, 0x85, 0xdc, 0x30, 0xd2, 0x00};
static const uint8_t kGoPro[] = {0xf2, 0x02, 0x02, 0x01};

void each_camera_reads_its_own_model_byte()
{
    uint8_t model = 0;
    TEST_ASSERT_TRUE(djiAdvertisedModel(kNano, sizeof(kNano), model));
    TEST_ASSERT_EQUAL_HEX8(0x19, model);
    TEST_ASSERT_TRUE(djiAdvertisedModel(kAction6, 3, model));
    TEST_ASSERT_EQUAL_HEX8(0x18, model);
}

void another_company_or_a_field_without_a_model_byte_is_refused()
{
    const uint8_t swapped[] = {0x08, 0xaa, 0x19, 0x00};
    uint8_t model = 0x5a;
    TEST_ASSERT_FALSE(djiAdvertisedModel(kGoPro, sizeof(kGoPro), model));
    TEST_ASSERT_FALSE(djiAdvertisedModel(swapped, sizeof(swapped), model));
    TEST_ASSERT_FALSE(djiAdvertisedModel(kAction6, 2, model));
    TEST_ASSERT_FALSE(djiAdvertisedModel(nullptr, 0, model));
    TEST_ASSERT_EQUAL_HEX8(0x5a, model);
}

static const uint16_t kServices[] = {0x180F, 0x1812, kDjiServiceUuid16};

static AdvertFacts facts(const uint8_t *mfr, uint8_t len, bool service)
{
    AdvertFacts f;
    f.mfr = mfr;
    f.mfrLen = len;
    f.services = kServices;
    f.serviceCount = service ? 3 : 2;
    return f;
}

// A row that speaks a protocol is named only with the service; one that speaks
// none by its byte alone. One answer, so no DJI driver's place in the registry
// changes it.
void a_spoken_row_needs_the_service_and_an_unspoken_row_does_not()
{
    AdvertIdentity id = djiAdvertIdentity(facts(kAction6, sizeof(kAction6), true));
    TEST_ASSERT_EQUAL(CameraMaker::Dji, id.maker);
    TEST_ASSERT_EQUAL(CameraModel::OsmoAction6, id.model);
    TEST_ASSERT_FALSE(djiAdvertIdentity(facts(kAction6, sizeof(kAction6), false)).recognised());

    id = djiAdvertIdentity(facts(kNano, sizeof(kNano), true));
    TEST_ASSERT_EQUAL(CameraModel::OsmoNano, id.model);
    TEST_ASSERT_FALSE(djiAdvertIdentity(facts(kNano, sizeof(kNano), false)).recognised());

    const uint8_t action4[] = {0xaa, 0x08, 0x14, 0x00, 0xfa, 0x00};
    id = djiAdvertIdentity(facts(action4, sizeof(action4), false));
    TEST_ASSERT_EQUAL(CameraModel::OsmoAction4, id.model);

    const uint8_t unknownByte[] = {0xaa, 0x08, 0x1a, 0x00};
    TEST_ASSERT_FALSE(djiAdvertIdentity(facts(unknownByte, sizeof(unknownByte), true)).recognised());
    TEST_ASSERT_FALSE(djiAdvertIdentity(facts(kGoPro, sizeof(kGoPro), true)).recognised());
    TEST_ASSERT_FALSE(djiAdvertIdentity(AdvertFacts()).recognised());
}

// The battery push the Action 6 interleaves: 47 bytes by its own length field.
void a_duml_frame_declares_its_length()
{
    const uint8_t battery[] = {0x55, 0x2f, 0x04, 0x63, 0x05, 0x25, 0x4d, 0x05, 0x00, 0x0d, 0x02, 0x00};
    uint16_t total = 0;
    TEST_ASSERT_TRUE(djiDumlFrameLength(battery, sizeof(battery), total));
    TEST_ASSERT_EQUAL_UINT16(47, total);
    const uint8_t rsdk[] = {0xaa, 0x13, 0x00};
    TEST_ASSERT_FALSE(djiDumlFrameLength(rsdk, sizeof(rsdk), total));
    TEST_ASSERT_FALSE(djiDumlFrameLength(battery, 2, total));
    TEST_ASSERT_FALSE(djiDumlFrameLength(nullptr, 0, total));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(each_camera_reads_its_own_model_byte);
    RUN_TEST(another_company_or_a_field_without_a_model_byte_is_refused);
    RUN_TEST(a_spoken_row_needs_the_service_and_an_unspoken_row_does_not);
    RUN_TEST(a_duml_frame_declares_its_length);
    return UNITY_END();
}
