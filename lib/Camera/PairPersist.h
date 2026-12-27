#pragma once

#include "CameraRecord.h"

bool cameraPersistPaired(CameraRecord &record);

void cameraReleaseBond(const CameraRecord &record);

bool cameraMakeRoomForBond(const CameraRecord &record);

bool cameraPairingWouldReplaceSet();
