#pragma once

#include <stdint.h>

#include "ActiveCamera.h"
#include "CameraBond.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "ConfigRuntime.h"
#include "Pairing.h"
#include "SetupRequest.h"

// The Pair sheet's requests and Remove Camera, on the camera objects a
// composition owns: what setupStartDiscovery(), setupPairCamera() and
// setupRemoveCamera() (SetupApply.h) do once the composition has named its
// objects. Loop task. `functionOn` is the camera function as this boot loaded
// it; with it off nothing scans or binds.
class CameraRequests
{
public:
    // Each refusal is before any scan.
    static SetupRefusal startDiscovery(bool functionOn, const CameraSet &set, CameraScan &scan, uint32_t now);

    // `bond` names a candidate of the open scan. None means the bind now runs;
    // any refusal means it never started.
    static SetupRefusal pair(bool functionOn, CameraScan &scan, Pairing &pairing, const BleBond &bond, uint32_t now);

    // Removing the active camera drops its link first. The set follows the
    // stores only when the removal committed.
    static CommitResult remove(ConfigRuntime &runtime, ActiveCamera &active, CameraSet &set, uint8_t slot);
};
