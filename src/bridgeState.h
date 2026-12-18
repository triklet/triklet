#pragma once

#include <stdint.h>

#include "BridgeMode.h"

BridgeMode bridgeMode();

void bridgeEnterRun(uint32_t now);

void bridgeEnterSetup();
