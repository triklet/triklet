#pragma once

#include "CameraRecord.h"

// Implemented by ConfigRuntime, which owns the stores; the native suites bind
// their own.

// True when the pair record committed; a configuration entry that did not lands
// at the next commit. On true `record` carries the default names back; on false
// nothing changed.
bool cameraPersistPaired(CameraRecord &record);

// After a bind that did not pair. A no-op where the camera keeps its own
// registration.
void cameraReleaseBond(const CameraRecord &record);

// True when the key store has room for this bind's bond, after removing bonds
// no record names.
bool cameraMakeRoomForBond(const CameraRecord &record);
