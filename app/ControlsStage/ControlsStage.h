#pragma once

#include <stdint.h>

#include "ConfigDocument.h"
#include "ControlSet.h"

void controlsStageUpdate(uint32_t now, const BridgeConfig &bridge, bool run);

const ControlSet &controlsStageSet();
