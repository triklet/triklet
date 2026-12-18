#pragma once

#include <stdint.h>

#include "CameraDriver.h"

struct CameraProfile
{
    uint16_t supportedModes;
    uint16_t drivableModes;
    bool confirmed;

    CameraProfile()
        : supportedModes(0), drivableModes(0), confirmed(false) {}
    CameraProfile(uint16_t supported, uint16_t drivable, bool known)
        : supportedModes(supported), drivableModes(drivable), confirmed(known) {}
};

enum class CameraSupport : uint8_t
{
    Unsupported,
    Expected,
    Verified,
};

inline const char *cameraSupportName(CameraSupport s)
{
    switch (s)
    {
    case CameraSupport::Unsupported:
        return "Unsupported";
    case CameraSupport::Expected:
        return "Expected";
    case CameraSupport::Verified:
        return "Verified";
    }
    return "?";
}

CameraSupport cameraSupportFor(CameraModel model);

const CameraProfile &cameraProfileFor(CameraModel model);

uint16_t cameraModesLacked(const CameraProfile &profile);
uint16_t cameraModesLacked(CameraModel model);

enum class BindKeyHome : uint8_t
{
    Bridge,
    Camera,
};

BindKeyHome bindKeyHomeFor(CameraModel model);

struct CameraProtocolFacts
{
    BindKeyHome bindKeyHome;
    bool readinessNeedsActiveScan;
    bool advertisesReadiness;
    bool wakesByBroadcast;
};

const CameraProtocolFacts &cameraProtocolFacts(CameraProtocol protocol);

struct CameraModelFacts
{
    CameraModel model;
    CameraMaker maker;
    CameraProtocol protocol;
    CameraSupport support;
    uint32_t advertisedId;
    uint32_t reportedId;
    const char *name;
    const CameraProfile &profile;
};

constexpr uint8_t kCameraModelRows = static_cast<uint8_t>(CameraModel::Hero13Black) + 1;

const CameraModelFacts &cameraModelFacts(CameraModel model);

CameraModel cameraModelReported(CameraProtocol protocol, uint32_t id);
CameraModel cameraModelAdvertised(CameraMaker maker, uint32_t id);

const char *cameraShownName(const AdvertIdentity &id);

bool readinessNeedsActiveScan(CameraModel model);

bool advertisesReadiness(CameraModel model);

bool wakesByBroadcast(CameraModel model);
