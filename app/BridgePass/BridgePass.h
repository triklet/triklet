#pragma once

#include <stdint.h>

#include "BridgeMode.h"
#include "ConfigDocument.h"
#include "OsdFormatter.h"

struct HostFacts
{
    BridgeMode mode;
    const BridgeConfig &bridge;
    bool quiet;
    bool controlsHeld;
};

void bridgePass(uint32_t now, const HostFacts &host);

BridgeMode bridgeHostAfterControls(uint32_t now);

bool bridgeHostBeforeOsd(uint32_t now, OsdElements &feedback);

void bridgeHostServe(uint32_t now);
