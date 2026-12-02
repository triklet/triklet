#include "CameraProfile.h"

namespace
{
// Nothing established. Unknown is a record written by a release this one does
// not know: unconfirmed rather than empty-and-known.
const CameraProfile kUnconfirmed;

// The Osmo Nano, Expected in the compatibility lifecycle: the protocol is
// demonstrated on the bench and the finished driver is not qualified. Expected
// is support maturity and populates nothing: Change Mode keys the offered
// set by model and release. The masks are what a run has driven:
//
//   supported     the canonical modes: Video and Photo (cam_status byte-4 codes
//                 0x01 and 0x05) and Burst, a sub-mode of the Photo dial set by
//                 0x02/0xFB. The dial's Slo-Mo,
//                 TimeLapse and SuperNight are Other, a mode the
//                 camera is in and no mask enables.
//   drivable      the same three: the two codes a run has watched the camera
//                 take, and the sub-mode a run has set both ways.
//
// The Nano fills both of the OSD's capacity units, so element 2's 130PH form is
// achievable. Element 2 describes the camera's own store, never the Vision
// Dock's and never the sum: a capacity that grows when a dock is attached
// describes storage the camera may not be writing to. DumlProtocol decodes the
// camera's pair only; its test pins that on a docked capture.
const CameraProfile kOsmoNano(kCameraCanonicalModeMask,
                              kCameraCanonicalModeMask,
                              true);

// The GoPro, the one driver V1 claims.
//
// Three modes, supported and drivable. Video is a preset group, selected by a
// fixed id; on a HERO, Photo and Burst are the single and burst presets inside
// the Photo group, selected by the ids the driver discovers at connect.
// A camera in Slo-Mo etc. reports Other; a press to a canonical
// mode is the way out.
//
// If a camera never answers Get Preset Status, sendMode refuses Burst, so a
// Trigger from Photo is lost; the driver asks at Live and every few seconds. A
// Selector, which names its region, is unaffected.
const CameraProfile kGoPro(kCameraCanonicalModeMask,
                           kCameraCanonicalModeMask,
                           true);

// The Osmo Action 6 over R-SDK: Video and Photo, the two modes a probe commanded
// and watched the status push settle on; Burst is not provided, so it is a dead
// region. Expected on that probe, not Verified.
const uint16_t kVideoPhoto = cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo);
const CameraProfile kOsmoAction6(kVideoPhoto, kVideoPhoto, true);

// The MISSION 1 Pro offers the three canonical modes and the bridge drives two.
// After a firmware update the camera refused every command a run sent toward
// Burst, so Burst is a dead region on it.
const CameraProfile kMission1Pro(kCameraCanonicalModeMask, kVideoPhoto, true);

// A DUML camera remembers this bridge itself, and its awake bit needs an active scan.
// An R-SDK camera remembers the bridge too and advertises no awake bit at all: heard is awake, and
// asleep it is silent, so it is woken by a broadcast.
const CameraProtocolFacts kOpenGoPro{BindKeyHome::Bridge, false, true, false};
const CameraProtocolFacts kDuml{BindKeyHome::Camera, true, true, false};
const CameraProtocolFacts kRsdk{BindKeyHome::Camera, false, false, true};
const CameraProtocolFacts kNoProtocol{BindKeyHome::Bridge, false, false, false};

// Every row, at its model's index. A model added without a row, or out of
// order, fails the assertion below or the suite's row-order case.
const CameraModelFacts kRows[] = {
    // No name: the page words a camera whose model has no row.
    {CameraModel::Unknown, CameraMaker::None, CameraProtocol::None, CameraSupport::Unsupported, 0, 0, "", kUnconfirmed},
    // Expected until the camera-driver qualification suite passes, as the
    // Nano is.
    // The GoPro's advertisement carries the number Get Hardware Info reports.
    {CameraModel::GoPro, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 62, 62,
     "GoPro HERO12 Black", kGoPro},
    {CameraModel::OsmoNano, CameraMaker::Dji, CameraProtocol::Duml, CameraSupport::Expected, 0x19, 0, "DJI Osmo Nano",
     kOsmoNano},
    // The MISSION 1 Pro: Get Hardware Info's model 69. Expected on a protocol
    // probe that drove all three modes on the camera at H26.01.02.02.70; the
    // finished driver is not qualified. Burst is not driven (kMission1Pro).
    {CameraModel::Mission1Pro, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 69, 69,
     "GoPro Mission 1 Pro", kMission1Pro},
    // Other DJI cameras, by the model byte of their advertisement. The bytes are
    // KonradIT/osmosis's (207c5ca), only the Action 6's measured here; they name
    // a camera, never support one.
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
    // The Action 6 names itself 0xFF55 in R-SDK's connection request.
    {CameraModel::OsmoAction6, CameraMaker::Dji, CameraProtocol::Rsdk, CameraSupport::Expected, 0x18, 0xFF55,
     "DJI Osmo Action 6", kOsmoAction6},
    {CameraModel::OsmoPocket3, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x20, 0,
     "DJI Osmo Pocket 3", kUnconfirmed},
    {CameraModel::OsmoPocket4, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x21, 0,
     "DJI Osmo Pocket 4", kUnconfirmed},
    {CameraModel::OsmoPocket4Pro, CameraMaker::Dji, CameraProtocol::None, CameraSupport::Unsupported, 0x22, 0,
     "DJI Osmo Pocket 4 Pro", kUnconfirmed},
    // The HERO11 Black: model 58 (Open GoPro's BLE 2.0 table, whose HERO12 row
    // is the 62 ours reports), its Burst a preset like the HERO12's (setting 239
    // is the MISSION line's alone). Both confirmed by a probe that drove all
    // three modes and Record on the camera.
    {CameraModel::Hero11Black, CameraMaker::GoPro, CameraProtocol::OpenGoPro, CameraSupport::Expected, 58, 58,
     "GoPro HERO11 Black", kGoPro},
    // Unprobed, and Expected all the same: the website, not the bridge, states
    // a model's support. The numbers are the same BLE 2.0 table's, except the
    // HERO13's 65, which no primary source names. A wrong number is a refused
    // bind, never a misdriven camera.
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
