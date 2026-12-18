#include "BoardPins.h"
#include "Indicator.h"
#include "devIndicator.h"
#include "diagService.h"
#include "bridgeState.h"
#include "setupEntryService.h"

namespace
{

Indicator gIndicator;

void applyLevel(bool on, IndicatorColour colour)
{
    boardLed(on && colour == IndicatorColour::Red, on && colour == IndicatorColour::Green,
             on && colour == IndicatorColour::Blue);
}

} // namespace

void indicatorBegin()
{
    boardLedBegin();
    applyLevel(gIndicator.level(), gIndicator.colour());
}

void indicatorUpdate(uint32_t now)
{
    const Diagnostics &d = diagnostics();
    gIndicator.assertState(indicatorRenderingFor(d.internalFault(), bridgeMode() == BridgeMode::Setup,
                                                 d.mspSilent(), setupEntryEligible()));
    gIndicator.update(now);
    applyLevel(gIndicator.level(), gIndicator.colour());
}
