#include "loop.h"

#include "BridgePass.h"
#include "WifiPortal.h"
#include "bridgeState.h"
#include "configService.h"
#include "devButton.h"
#include "devIndicator.h"
#include "diagService.h"
#include "fcLinkService.h"
#include "setupEntryService.h"
#include "setupService.h"

void pump(uint32_t now)
{
    buttonUpdate(now);
    indicatorUpdate(now);
    fcLinkUpdate(now);
    bridgePass(now, {bridgeMode(), configDocument().bridge, false, false});
}

BridgeMode bridgeHostAfterControls(uint32_t now)
{
    setupEntryUpdate(now);
    const BridgeMode mode = bridgeMode();
    if (mode == BridgeMode::Setup)
    {
        setupServiceUpdate(now);
    }
    return mode;
}

bool bridgeHostBeforeOsd(uint32_t now, OsdElements &feedback)
{
    diagnosticsDerive(now);
    return setupEntryShow(now, feedback);
}

void bridgeHostServe(uint32_t now)
{
    setupServicePublish(now);
    wifiUpdate();
}
