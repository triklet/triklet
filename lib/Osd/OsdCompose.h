#pragma once

#include <stdint.h>

#include "OsdFormatter.h"

class CameraTruth;
struct CameraRecord;

// Which view the two elements show; the output goes to OsdWriter::show().

enum class OsdViewMode : uint8_t
{
    Boot,
    Setup,
    Run
};

struct OsdComposeInputs
{
    OsdViewMode mode; // Boot shows nothing

    OsdView camera; // from cameraOsdView()

    // SetupFeedback::show()'s answer; used in RUN only.
    bool feedbackShows;
    OsdElements feedback;

    // Shows blank, not OFFLINE: no telemetry was lost. In RUN the feedback
    // still takes element 1.
    bool cameraFunctionOff;

    OsdComposeInputs()
        : mode(OsdViewMode::Boot), feedbackShows(false), cameraFunctionOff(false)
    {
    }
};

void osdCompose(const OsdComposeInputs &in, OsdElements &out);

// Connecting, stale, lost and no camera all collapse to OFFLINE; a warning
// whose field is invalid is not raised; the capacity unit follows the mode.
void cameraOsdView(const CameraTruth &truth, const CameraRecord *active, OsdView &out, CameraLazy lazy = CameraLazy::None);
