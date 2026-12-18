#pragma once

#include <stdint.h>

#include "CameraLazy.h"
#include "CameraMode.h"

static const uint8_t kOsdElementChars = 15;
static const uint8_t kOsdNameChars = 4;

struct OsdElements
{
    char status[kOsdElementChars + 1];
    char media[kOsdElementChars + 1];
};

enum class OsdWarning : uint8_t
{
    RecStop,
    CamErr,
    CardFull,
    BatLow,
    CardLow,
};

inline uint8_t osdWarningBit(OsdWarning w)
{
    return (uint8_t)(1u << (uint8_t)w);
}

struct OsdView
{
    char name[kOsdNameChars + 1];

    bool offline;
    CameraLazy lazy;

    CameraMode mode;
    bool recording;
    bool capturing;
    uint32_t recordingSeconds;

    uint8_t warnings;

    bool batteryValid;
    uint8_t batteryPercent;
    CameraCapacity capacity;

    OsdView();
};

void osdFormat(const OsdView &v, OsdElements &out);

enum class OsdSetupRejection : uint8_t
{
    Armed,
    NoFc,
    Late,
};

void osdFormatSetupRejection(OsdSetupRejection r, OsdElements &out);

void osdFormatGestureProgress(uint8_t pumps, OsdElements &out);
