#pragma once

#include <stdint.h>

enum class CameraMode : uint8_t
{
    Video,
    Photo,
    Burst,
    Other,
};

static const uint8_t kCameraCanonicalModes = (uint8_t)CameraMode::Other;
static const uint8_t kCameraModes = kCameraCanonicalModes + 1;

inline bool cameraModeCanonical(CameraMode m)
{
    return (uint8_t)m < kCameraCanonicalModes;
}

constexpr uint16_t cameraModeBit(CameraMode m)
{
    return (uint16_t)(1u << (uint8_t)m);
}

static constexpr uint16_t kCameraCanonicalModeMask = (uint16_t)(cameraModeBit(CameraMode::Other) - 1u);

inline const char *cameraModeName(CameraMode m)
{
    switch (m)
    {
    case CameraMode::Video:
        return "Video";
    case CameraMode::Photo:
        return "Photo";
    case CameraMode::Burst:
        return "Burst";
    case CameraMode::Other:
        return "Other";
    }
    return "?";
}

enum class CameraCapacityUnit : uint8_t
{
    Minutes,
    Photos,
};

inline const char *cameraCapacityUnitName(CameraCapacityUnit u)
{
    return u == CameraCapacityUnit::Photos ? "Photos" : "Minutes";
}

struct CameraCapacity
{
    uint32_t value = 0;
    bool valid = false;
    CameraCapacityUnit unit = CameraCapacityUnit::Minutes;
};
