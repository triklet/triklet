// The protocol rows, and the model a camera reports at the bind refining the advertisement's.

#include <unity.h>

#include "ActiveCamera.h"
#include "CameraProfile.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "ConfigRuntime.h"
#include "Discovery.h"
#include "GoProProtocol.h"
#include "ImageDrivers.h"
#include "MemoryBlobStore.h"
#include "NullDriver.h"
#include "RuntimePersist.h"
#include "Pairing.h"
#include "ScriptedKeyStore.h"

void setUp()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
}
void tearDown() {}

namespace
{

// Binds on the first pass, after the camera has said what it is.
struct BindingDriver : NullDriver
{
    CameraModel reported = CameraModel::Unknown;
    CameraLinkState ls = CameraLinkState::Idle;
    CameraRecord last;
    bool pending = false;

    CameraProtocol protocol() const override { return CameraProtocol::OpenGoPro; }
    bool unlisted = false;

    CameraModel heldModel() const override { return reported; }
    bool heldModelUnlisted() const override { return unlisted; }
    void connect(const CameraRecord &r, uint32_t, bool) override
    {
        last = r;
        ls = CameraLinkState::Connecting;
    }
    void disconnect() override { ls = CameraLinkState::Idle; }
    CameraLinkState linkState() const override { return ls; }
    bool holds(const CameraRecord &) const override { return ls == CameraLinkState::Connected; }
    bool takeLinkEvent(CameraLinkEvent &out) override
    {
        if (!pending)
        {
            return false;
        }
        out = CameraLinkEvent::Connected;
        pending = false;
        return true;
    }
    void update(uint32_t) override
    {
        if (ls == CameraLinkState::Connecting)
        {
            keys.add(last.bond, last.bondLen);
            ls = CameraLinkState::Connected;
            pending = true;
        }
    }
};

struct Rig
{
    ConfigRuntime runtime;
    BindingDriver drv;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    ActiveCamera active;
    Pairing pairing;

    Rig()
        : scan(drivers), set(scan, 5000), active(set, drivers), pairing(set, drivers, active, scan)
    {
        persistRuntime = &runtime;
        drivers.add(drv);
        runtime.begin();
    }

    // The model the next boot loads for the camera this bind pairs.
    CameraModel pairedModel()
    {
        DiscoveryCandidate c;
        c.bond.addr[0] = 0x40;
        c.bond.type = 1;
        c.identity.model = CameraModel::GoPro;
        TEST_ASSERT_EQUAL(PairingStart::Started, pairing.start(c, 1000));
        pairing.update(1010);
        TEST_ASSERT_EQUAL(PairingOutcome::Paired, pairing.outcome());
        TEST_ASSERT_EQUAL(set.bySlot(1)->model, pairedSlotModel());
        return set.bySlot(1)->model;
    }

    CameraModel pairedSlotModel()
    {
        ConfigRuntime next;
        next.begin();
        return next.pairs().records[0].model;
    }
};

// A HERO12 Black's answer to the model query: the model number, then its name.
const uint8_t kHero12Answer[] = {0x3C, 0x00, 0x04, 0x00, 0x00, 0x00, 0x3E, 0x0C, 'H', 'E', 'R',
                                 'O', '1', '2', ' ', 'B', 'l', 'a', 'c', 'k'};

// The MISSION 1 Pro's answer as a protocol probe recorded it, reassembled, as
// far as its name.
const uint8_t kMission1ProAnswer[] = {0x3C, 0x00, 0x04, 0x00, 0x00, 0x00, 0x45, 0x0D, 'M', 'I', 'S', 'S',
                                      'I', 'O', 'N', ' ', '1', ' ', 'P', 'R', 'O'};

} // namespace

void the_hardware_answer_carries_the_model_number()
{
    uint32_t id = 0;
    TEST_ASSERT_TRUE(goproParseHardwareModel(kHero12Answer, sizeof kHero12Answer, id));
    TEST_ASSERT_EQUAL_UINT32(62, id);
    TEST_ASSERT_TRUE(goproParseHardwareModel(kMission1ProAnswer, sizeof kMission1ProAnswer, id));
    TEST_ASSERT_EQUAL_UINT32(69, id);
}

void a_refused_or_short_answer_carries_none()
{
    const uint8_t refused[] = {0x3C, 0x01};
    const uint8_t empty[] = {0x3C, 0x00, 0x00};
    uint32_t id = 7;
    TEST_ASSERT_FALSE(goproParseHardwareModel(refused, sizeof refused, id));
    TEST_ASSERT_FALSE(goproParseHardwareModel(empty, sizeof empty, id));
    TEST_ASSERT_FALSE(goproParseHardwareModel(kHero12Answer, 6, id));
    TEST_ASSERT_EQUAL_UINT32(7, id);
}

void a_reported_id_names_a_model_only_within_its_protocol()
{
    TEST_ASSERT_TRUE(cameraModelReported(CameraProtocol::OpenGoPro, 62) == CameraModel::GoPro);
    TEST_ASSERT_EQUAL_STRING("GoPro HERO12 Black", cameraModelName(CameraModel::GoPro));
    TEST_ASSERT_TRUE(cameraModelReported(CameraProtocol::OpenGoPro, 69) == CameraModel::Mission1Pro);
    TEST_ASSERT_TRUE(cameraModelReported(CameraProtocol::Duml, 69) == CameraModel::Unknown);
    TEST_ASSERT_TRUE(cameraModelReported(CameraProtocol::OpenGoPro, 58) == CameraModel::Hero11Black);
    TEST_ASSERT_EQUAL_STRING("GoPro HERO11 Black", cameraModelName(CameraModel::Hero11Black));
    TEST_ASSERT_TRUE(cameraModelReported(CameraProtocol::OpenGoPro, 0x4a) == CameraModel::Unknown);
    TEST_ASSERT_TRUE(cameraModelReported(CameraProtocol::Duml, 62) == CameraModel::Unknown);
    TEST_ASSERT_TRUE(cameraModelReported(CameraProtocol::Duml, 0) == CameraModel::Unknown);
}

void every_protocol_places_no_empty_advert_and_its_models_share_its_facts()
{
    const ImageDrivers image;
    const CameraDriver *const drivers[] = {&image.gopro, &image.nano};
    for (const CameraDriver *d : drivers)
    {
        TEST_ASSERT_FALSE(d->advertIdentity(AdvertFacts()).recognised());
        TEST_ASSERT_TRUE(d->advertReadiness(AdvertFacts()) == CameraReadiness::Unknown);
    }
    for (uint8_t v = 1; v < kCameraModelRows; v++)
    {
        const CameraModel m = static_cast<CameraModel>(v);
        const CameraProtocolFacts &p = cameraProtocolFacts(cameraModelFacts(m).protocol);
        TEST_ASSERT_TRUE(bindKeyHomeFor(m) == p.bindKeyHome);
        TEST_ASSERT_EQUAL(p.readinessNeedsActiveScan, readinessNeedsActiveScan(m));
    }
    TEST_ASSERT_FALSE(CameraDrivers().advertIdentity(AdvertFacts()).recognised());
}

void the_bind_keeps_the_advertised_model_when_the_camera_names_none()
{
    Rig r;
    TEST_ASSERT_TRUE(r.pairedModel() == CameraModel::GoPro);
}

// No second model of one protocol exists yet, so the stub reports the other row.
void the_bind_stores_the_model_the_camera_reported()
{
    Rig r;
    r.drv.reported = CameraModel::OsmoNano;
    TEST_ASSERT_TRUE(r.pairedModel() == CameraModel::OsmoNano);
}

// A model this release does not list is refused, and the bind leaves nothing behind.
void the_bind_refuses_a_model_the_release_does_not_list()
{
    Rig r;
    r.drv.unlisted = true;
    DiscoveryCandidate c;
    c.bond.addr[0] = 0x40;
    c.bond.type = 1;
    c.identity.model = CameraModel::GoPro;
    TEST_ASSERT_EQUAL(PairingStart::Started, r.pairing.start(c, 1000));
    r.pairing.update(1010);
    TEST_ASSERT_EQUAL(PairingOutcome::UnsupportedModel, r.pairing.outcome());
    TEST_ASSERT_NULL(r.set.bySlot(1));
    TEST_ASSERT_EQUAL_UINT8(0, keys.bondCount());
    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_FALSE(next.pairs().records[0].used());
}

// A candidate whose advertisement named no listed model is not bound,
// nor one named only by its advertisement (an Unsupported model), and the
// camera held for it is left alone.
void a_candidate_with_no_listed_model_is_not_bound()
{
    Rig r;
    DiscoveryCandidate c;
    c.bond.addr[0] = 0x40;
    c.bond.type = 1;
    c.identity = AdvertIdentity(CameraMaker::GoPro, CameraModel::Unknown);
    TEST_ASSERT_EQUAL(PairingStart::NotServed, r.pairing.start(c, 1000));
    c.identity = AdvertIdentity(CameraMaker::Dji, CameraModel::OsmoAction6);
    TEST_ASSERT_EQUAL(PairingStart::NotServed, r.pairing.start(c, 1000));
    TEST_ASSERT_TRUE(r.drv.ls == CameraLinkState::Idle);
    TEST_ASSERT_NULL(r.set.bySlot(1));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_hardware_answer_carries_the_model_number);
    RUN_TEST(a_refused_or_short_answer_carries_none);
    RUN_TEST(a_reported_id_names_a_model_only_within_its_protocol);
    RUN_TEST(every_protocol_places_no_empty_advert_and_its_models_share_its_facts);
    RUN_TEST(the_bind_keeps_the_advertised_model_when_the_camera_names_none);
    RUN_TEST(the_bind_stores_the_model_the_camera_reported);
    RUN_TEST(the_bind_refuses_a_model_the_release_does_not_list);
    RUN_TEST(a_candidate_with_no_listed_model_is_not_bound);
    return UNITY_END();
}
