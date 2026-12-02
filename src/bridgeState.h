#pragma once

#include <stdint.h>

#include "BridgeMode.h"

// The one BridgeMode, owned here as rx_main.cpp owns connectionState.
BridgeMode bridgeMode();

// BOOT -> RUN once local initialisation is complete; a second call is a no-op.
void bridgeEnterRun(uint32_t now);

// RUN -> SETUP; setupEntryService is the one caller. Leaving SETUP is a
// restart.
void bridgeEnterSetup();
