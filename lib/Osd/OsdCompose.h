#pragma once

#include <stdint.h>

#include "OsdFormatter.h"

class CameraTruth;
struct CameraRecord;

enum class OsdViewMode : uint8_t
{
    Boot,
    Setup,
    Run
};

struct OsdComposeInputs
{
    OsdViewMode mode;

    OsdView camera;

    bool feedbackShows;
    OsdElements feedback;

    bool cameraFunctionOff;

    OsdComposeInputs()
        : mode(OsdViewMode::Boot), feedbackShows(false), cameraFunctionOff(false)
    {
    }
};

void osdCompose(const OsdComposeInputs &in, OsdElements &out);

void cameraOsdView(const CameraTruth &truth, const CameraRecord *active, OsdView &out, CameraLazy lazy = CameraLazy::None);
