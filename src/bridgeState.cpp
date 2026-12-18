#include "bridgeState.h"

#include <Arduino.h>

#include "generated/target.h"
#include "setupEntryService.h"

namespace
{

BridgeMode gMode = BridgeMode::Boot;

} // namespace

BridgeMode bridgeMode()
{
    return gMode;
}

void bridgeEnterRun(uint32_t now)
{
    if (!bridgeModeMayEnter(gMode, BridgeMode::Run))
    {
        return;
    }
    gMode = BridgeMode::Run;
    setCpuFrequencyMhz(CB_RUN_CPU_MHZ);
    setupEntryBegin(now);
}

void bridgeEnterSetup()
{
    if (!bridgeModeMayEnter(gMode, BridgeMode::Setup))
    {
        return;
    }
    gMode = BridgeMode::Setup;
}
