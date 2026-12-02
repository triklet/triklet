#include "BoardPins.h"
#include "Indicator.h"
#include "devIndicator.h"
#include "diagService.h"
#include "bridgeState.h"
#include "setupEntryService.h"

// The status indicator's backend: a level and a colour, realised as whatever
// the board carries (WS2812 on the bench, plain GPIO on the product).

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
    // Before the first pass: a dark indicator reads as an unpowered bridge.
    applyLevel(gIndicator.level(), gIndicator.colour());
}

void indicatorUpdate(uint32_t now)
{
    // The indicator's rendering from the mode, the condition set and the
    // Setup-entry window: Diagnostics' two answers, nothing read from a
    // producer directly (so it cannot disagree with the other presentations),
    // and whether a pump could still count. Re-asserting is a no-op, so it runs
    // every pass.
    const Diagnostics &d = diagnostics();
    gIndicator.assertState(indicatorRenderingFor(d.internalFault(), bridgeMode() == BridgeMode::Setup,
                                                 d.mspSilent(), setupEntryEligible()));
    gIndicator.update(now);
    applyLevel(gIndicator.level(), gIndicator.colour());
}
