// The per-model rows and the protocol rule the default canServe reads.

#include <unity.h>

#include "CameraDrivers.h"
#include "CameraProfile.h"
#include "DumlProtocol.h"
#include "ImageDrivers.h"
#include "NullDriver.h"

void setUp() {}
void tearDown() {}

struct StubDriver : NullDriver
{
    explicit StubDriver(CameraModel m)
        : family(m) {}

    CameraProtocol protocol() const override { return cameraModelFacts(family).protocol; }

    CameraModel family;
};

static CameraRecord recordOf(CameraModel m)
{
    CameraRecord r;
    r.slot = 1;
    r.model = m;
    return r;
}

// Every row sits at its model's index; a model past the rows is Unknown's.
void every_row_sits_at_its_model()
{
    for (unsigned v = 0; v <= 0xFF; v++)
    {
        const CameraModel model = static_cast<CameraModel>(v);
        const CameraModel at = v < kCameraModelRows ? model : CameraModel::Unknown;
        TEST_ASSERT_TRUE(cameraModelFacts(model).model == at);
    }
    TEST_ASSERT_TRUE(cameraModelFacts(CameraModel::Unknown).protocol == CameraProtocol::None);
}

// A row that speaks a protocol has a driver in the image, which matches no
// empty advertisement; one that speaks none is named by its advertisement
// alone: Unsupported, served by no driver.
void every_row_is_served_or_named_by_its_advertisement()
{
    const ImageDrivers image;
    for (uint8_t v = 1; v < kCameraModelRows; v++)
    {
        const CameraModel m = static_cast<CameraModel>(v);
        const CameraModelFacts &f = cameraModelFacts(m);
        const CameraDriver *d = image.drivers.forRecord(recordOf(m));
        TEST_ASSERT_EQUAL_STRING(f.name, cameraModelName(m));
        if (f.protocol != CameraProtocol::None)
        {
            TEST_ASSERT_NOT_NULL(d);
            TEST_ASSERT_FALSE(d->advertIdentity(AdvertFacts()).recognised());
            TEST_ASSERT_TRUE(d->advertReadiness(AdvertFacts()) == CameraReadiness::Unknown);
        }
        else
        {
            TEST_ASSERT_NULL(d);
            TEST_ASSERT_TRUE(f.support == CameraSupport::Unsupported);
            TEST_ASSERT_TRUE(f.advertisedId != 0);
        }
    }
}

void a_driver_serves_the_models_of_its_protocol_and_nothing_unplaced()
{
    StubDriver gopro(CameraModel::GoPro);
    StubDriver lost(CameraModel::Unknown);
    TEST_ASSERT_TRUE(gopro.canServe(recordOf(CameraModel::GoPro)));
    TEST_ASSERT_FALSE(gopro.canServe(recordOf(CameraModel::OsmoNano)));
    TEST_ASSERT_FALSE(gopro.canServe(recordOf(CameraModel::Unknown)));
    TEST_ASSERT_FALSE(lost.canServe(recordOf(CameraModel::Unknown)));
}

void the_registry_takes_one_driver_per_protocol()
{
    StubDriver gopro(CameraModel::GoPro);
    StubDriver again(CameraModel::GoPro);
    StubDriver nano(CameraModel::OsmoNano);
    CameraDrivers drivers;
    TEST_ASSERT_TRUE(drivers.add(gopro));
    TEST_ASSERT_FALSE(drivers.add(again));
    TEST_ASSERT_TRUE(drivers.add(nano));
    TEST_ASSERT_EQUAL_PTR(&nano, drivers.forRecord(recordOf(CameraModel::OsmoNano)));
}

// Every row its maker's advertisement carries an id for is placed back by that
// id, and by no other maker's; an id no row carries places nothing.
void an_advertised_id_places_its_row_within_its_maker()
{
    for (uint8_t v = 1; v < kCameraModelRows; v++)
    {
        const CameraModel m = static_cast<CameraModel>(v);
        const CameraModelFacts &f = cameraModelFacts(m);
        if (f.advertisedId == 0)
        {
            continue;
        }
        TEST_ASSERT_TRUE(cameraModelAdvertised(f.maker, f.advertisedId) == m);
        const CameraMaker other = f.maker == CameraMaker::GoPro ? CameraMaker::Dji : CameraMaker::GoPro;
        TEST_ASSERT_TRUE(cameraModelAdvertised(other, f.advertisedId) != m);
    }
    TEST_ASSERT_TRUE(cameraModelAdvertised(CameraMaker::GoPro, 0x4a) == CameraModel::Unknown);
    TEST_ASSERT_TRUE(cameraModelAdvertised(CameraMaker::Dji, 0x1a) == CameraModel::Unknown);
    TEST_ASSERT_TRUE(cameraModelAdvertised(CameraMaker::None, 62) == CameraModel::Unknown);
    // The Nano's row and the codec's classifier read the same byte.
    TEST_ASSERT_EQUAL_UINT(kDumlModelNano, cameraModelFacts(CameraModel::OsmoNano).advertisedId);
}

// Every row whose camera names itself at the bind is placed back by that id,
// in its protocol's namespace, and no earlier row carries the same id.
void a_reported_id_places_its_row_within_its_protocol()
{
    for (uint8_t v = 1; v < kCameraModelRows; v++)
    {
        const CameraModel m = static_cast<CameraModel>(v);
        const CameraModelFacts &f = cameraModelFacts(m);
        if (f.reportedId != 0)
        {
            TEST_ASSERT_TRUE(cameraModelReported(f.protocol, f.reportedId) == m);
        }
    }
}

// A candidate is shown by its row, or with none by its maker alone.
void a_candidate_is_shown_by_its_row_or_its_maker()
{
    TEST_ASSERT_EQUAL_STRING("GoPro HERO12 Black", cameraShownName(AdvertIdentity(CameraMaker::GoPro, CameraModel::GoPro)));
    TEST_ASSERT_EQUAL_STRING("GoPro", cameraShownName(AdvertIdentity(CameraMaker::GoPro, CameraModel::Unknown)));
    TEST_ASSERT_EQUAL_STRING("DJI Osmo Action 6", cameraShownName(AdvertIdentity(CameraMaker::Dji, CameraModel::OsmoAction6)));
    TEST_ASSERT_EQUAL_STRING("", cameraShownName(AdvertIdentity()));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(every_row_sits_at_its_model);
    RUN_TEST(every_row_is_served_or_named_by_its_advertisement);
    RUN_TEST(a_driver_serves_the_models_of_its_protocol_and_nothing_unplaced);
    RUN_TEST(the_registry_takes_one_driver_per_protocol);
    RUN_TEST(an_advertised_id_places_its_row_within_its_maker);
    RUN_TEST(a_reported_id_places_its_row_within_its_protocol);
    RUN_TEST(a_candidate_is_shown_by_its_row_or_its_maker);
    return UNITY_END();
}
