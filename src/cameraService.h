#pragma once

#include "CameraStack.h"

// The standalone's begin calls for the camera stack.

// BOOT, before the configuration: reconciliation asks NimBLE for its bonds.
void cameraServiceRadioBegin();

// BOOT, after the configuration loads.
void cameraServiceBegin();
