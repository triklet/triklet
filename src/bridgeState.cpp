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
    // RUN runs at the target's RUN clock (CB_RUN_CPU_MHZ, target data). The
    // loop never idles, so the core clock is the largest term in the RUN draw.
    // The peripheral bus stays at 80 MHz on every admitted step, so the FC
    // link's baud is untouched. BOOT keeps the build clock; SETUP, entered only
    // from RUN, keeps this one.
    setCpuFrequencyMhz(CB_RUN_CPU_MHZ);
    // The Setup-entry window runs from this now, not a second read of the
    // clock.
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
