#include "CameraProfile.h"

namespace
{
const CameraProfile kUnconfirmed;

const CameraProfile kOsmoNano(kCameraCanonicalModeMask,
                              kCameraCanonicalModeMask,
                              true);

const CameraProfile kGoPro(kCameraCanonicalModeMask,
                           kCameraCanonicalModeMask,
                           true);

const uint16_t kVideoPhoto = cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo);
const CameraProfile kOsmoAction6(kVideoPhoto, kVideoPhoto, true);

const CameraProfile kMission1Pro(kCameraCanonicalModeMask, kVideoPhoto, true);

const CameraProtocolFacts kOpenGoPro{BindKeyHome::Bridge, false, true, false};
const CameraProtocolFacts kDuml{BindKeyHome::Camera, true, true, false};
const CameraProtocolFacts kRsdk{BindKeyHome::Camera, false, false, true};
const CameraProtocolFacts kNoProtocol{BindKeyHome::Bridge, false, false, false};

const CameraModelFacts kRows[] = {
    {CameraModel::Unknown, CameraMaker::None, CameraProtocol::None, CameraSupport::Unsupported, 0, 0, "", kUnconfirmed},
    {CameraModel::GoPro, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 62, 62,
     "GoPro HERO12 Black", kGoPro},
    {CameraModel::OsmoNano, CameraMaker::Dji, CameraProtocol::Duml, CameraSupport::Expected, 0x19, 0, "DJI Osmo Nano",
     kOsmoNano},
    {CameraModel::Mission1Pro, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 69, 69,
     "GoPro Mission 1 Pro", kMission1Pro},
    {CameraModel::OsmoAction, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x06, 0,
     "DJI Osmo Action", kUnconfirmed},
    {CameraModel::OsmoAction2, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x10, 0,
     "DJI Osmo Action 2", kUnconfirmed},
    {CameraModel::OsmoAction3, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x12, 0,
     "DJI Osmo Action 3", kUnconfirmed},
    {CameraModel::OsmoAction4, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x14, 0,
     "DJI Osmo Action 4", kUnconfirmed},
    {CameraModel::OsmoAction5Pro, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x15, 0,
     "DJI Osmo Action 5 Pro", kUnconfirmed},
    {CameraModel::Osmo360, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x17, 0,
     "DJI Osmo 360", kUnconfirmed},
    {CameraModel::OsmoAction6, CameraMaker::Dji, CameraProtocol::Rsdk, CameraSupport::Expected, 0x18, 0xFF55,
     "DJI Osmo Action 6", kOsmoAction6},
    {CameraModel::OsmoPocket3, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x20, 0,
     "DJI Osmo Pocket 3", kUnconfirmed},
    {CameraModel::OsmoPocket4, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x21, 0,
     "DJI Osmo Pocket 4", kUnconfirmed},
    {CameraModel::OsmoPocket4Pro, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x22, 0,
     "DJI Osmo Pocket 4 Pro", kUnconfirmed},
    {CameraModel::Hero11Black, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 58, 58,
     "GoPro HERO11 Black", kGoPro},
    {CameraModel::Hero9Black, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 55, 55,
     "GoPro HERO9 Black", kGoPro},
    {CameraModel::Hero10Black, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 57, 57,
     "GoPro HERO10 Black", kGoPro},
    {CameraModel::Hero11BlackMini, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 60, 60,
     "GoPro HERO11 Black Mini", kGoPro},
    {CameraModel::Hero13Black, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 65, 65,
     "GoPro HERO13 Black", kGoPro},
};
static_assert(sizeof kRows / sizeof kRows[0] == kCameraModelRows, "a model without a row");
} // namespace

const CameraProtocolFacts &cameraProtocolFacts(CameraProtocol protocol)
{
    switch (protocol)
    {
    case CameraProtocol::OpenGoPro:
        return kOpenGoPro;
    case CameraProtocol::Duml:
        return kDuml;
    case CameraProtocol::Rsdk:
        return kRsdk;
    case CameraProtocol::None:
        break;
    }
    return kNoProtocol;
}

const CameraModelFacts &cameraModelFacts(CameraModel model)
{
    const uint8_t v = static_cast<uint8_t>(model);
    return kRows[v < kCameraModelRows ? v : 0];
}

const char *cameraModelName(CameraModel m)
{
    return cameraModelFacts(m).name;
}

CameraModel cameraModelReported(CameraProtocol protocol, uint32_t id)
{
    for (const CameraModelFacts &f : kRows)
    {
        if (id != 0 && f.protocol == protocol && f.reportedId == id)
        {
            return f.model;
        }
    }
    return CameraModel::Unknown;
}

CameraModel cameraModelAdvertised(CameraMaker maker, uint32_t id)
{
    for (const CameraModelFacts &f : kRows)
    {
        if (id != 0 && f.maker == maker && f.advertisedId == id)
        {
            return f.model;
        }
    }
    return CameraModel::Unknown;
}

static const char *cameraMakerName(CameraMaker maker)
{
    switch (maker)
    {
    case CameraMaker::GoPro:
        return "GoPro";
    case CameraMaker::Dji:
        return "DJI";
    case CameraMaker::None:
        break;
    }
    return "";
}

const char *cameraShownName(const AdvertIdentity &id)
{
    return id.model != CameraModel::Unknown ? cameraModelName(id.model) : cameraMakerName(id.maker);
}

CameraSupport cameraSupportFor(CameraModel model)
{
    return cameraModelFacts(model).support;
}

BindKeyHome bindKeyHomeFor(CameraModel model)
{
    return cameraProtocolFacts(cameraModelFacts(model).protocol).bindKeyHome;
}

bool readinessNeedsActiveScan(CameraModel model)
{
    return cameraProtocolFacts(cameraModelFacts(model).protocol).readinessNeedsActiveScan;
}

bool advertisesReadiness(CameraModel model)
{
    return cameraProtocolFacts(cameraModelFacts(model).protocol).advertisesReadiness;
}

bool wakesByBroadcast(CameraModel model)
{
    return cameraProtocolFacts(cameraModelFacts(model).protocol).wakesByBroadcast;
}

const CameraProfile &cameraProfileFor(CameraModel model)
{
    return cameraModelFacts(model).profile;
}

uint16_t cameraModesLacked(const CameraProfile &p)
{
    return p.confirmed ? (uint16_t)(kCameraCanonicalModeMask & ~p.drivableModes) : 0;
}

uint16_t cameraModesLacked(CameraModel model)
{
    return cameraModesLacked(cameraProfileFor(model));
}
