#pragma once

#include <stdint.h>

#include "ActiveCamera.h"
#include "CameraBond.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "ConfigRuntime.h"
#include "Pairing.h"
#include "SetupRequest.h"

class CameraRequests
{
public:
    static SetupRefusal startDiscovery(bool functionOn, const CameraSet &set, CameraScan &scan, uint32_t now);

    static SetupRefusal pair(bool functionOn, CameraScan &scan, Pairing &pairing, const BleBond &bond, uint32_t now);

    static CommitResult remove(ConfigRuntime &runtime, ActiveCamera &active, CameraSet &set, uint8_t slot);
};
