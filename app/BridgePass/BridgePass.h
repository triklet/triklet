#pragma once

#include <stdint.h>

#include "BridgeMode.h"
#include "ConfigDocument.h"
#include "OsdFormatter.h"

// One pass of the bridge over the four stages, in the order every product
// runs. The host builds the link and begins each stage first. Loop task.

// What the host alone knows as the pass starts.
struct HostFacts
{
    BridgeMode mode;            // the camera step and the controls run in it
    const BridgeConfig &bridge; // the saved configuration
};

void bridgePass(uint32_t now, const HostFacts &host);

// The host's steps inside the pass; each product implements them.

// After the controls, on the same sample. Returns the mode the rest of the
// pass runs in.
BridgeMode bridgeHostAfterControls(uint32_t now);

// After the camera settles. True with `feedback` filled, which then shows in
// place of the camera's elements.
bool bridgeHostBeforeOsd(uint32_t now, OsdElements &feedback);

// Setup only, last.
void bridgeHostServe(uint32_t now);
