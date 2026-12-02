#pragma once

#include <stdint.h>

#include "ConfigDocument.h"
#include "ControlSet.h"

// The controls' pass: the one set, the route to the camera and the Setup
// monitor's notes. Loop task.

// Every pass, after the FC stage's and the camera stack's update. The set
// follows `bridge` and sees every sample; only the routing is gated. run: the
// host's mode lets a control reach the camera outside Setup.
void controlsStageUpdate(uint32_t now, const BridgeConfig &bridge, bool run);

// The set the bridge acts on, for the Setup monitor.
const ControlSet &controlsStageSet();
