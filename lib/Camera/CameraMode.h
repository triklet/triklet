#pragma once

#include <stdint.h>

// One list for what a camera is in, what Change Mode commands and what the OSD
// prints. Other is any preset a driver cannot map (timelapse, slow motion), so
// an unknown mode never leaves the last canonical one on screen; it is never
// enabled, targeted or recorded in. Photo means single.
enum class CameraMode : uint8_t
{
    Video, // VID READY
    Photo, // PHO READY -- single capture
    Burst, // BST READY -- the burst the camera is set up for
    Other, // OTH -- no READY: the bridge does not operate this mode
};

// Other is last and everything below it is canonical; the counts, predicate and
// mask follow.
static const uint8_t kCameraCanonicalModes = (uint8_t)CameraMode::Other;
static const uint8_t kCameraModes = kCameraCanonicalModes + 1;

// Compares the index, so an out-of-range cast is not canonical.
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
    Minutes, // video modes: 42MIN
    Photos,  // Photo and Burst: 130PH, in the camera's own count
};

inline const char *cameraCapacityUnitName(CameraCapacityUnit u)
{
    return u == CameraCapacityUnit::Photos ? "Photos" : "Minutes";
}

// Default-built, blank.
struct CameraCapacity
{
    uint32_t value = 0;
    bool valid = false;
    CameraCapacityUnit unit = CameraCapacityUnit::Minutes;
};
