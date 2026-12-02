#include "generated/target.h"
#include "BoardPins.h"
#include "SetupButton.h"
#include "devButton.h"
#include "bridgeState.h"
#include "setupEntryService.h"

// ExpressLRS devButton.cpp cut to one action. The request needs nothing
// persistent and no FC; whether it is admitted is SetupEntry's.

namespace
{

#if CB_LOCAL_INPUT
SetupButton gButton;
uint32_t gNextSample = 0;
#endif

} // namespace

void buttonBegin()
{
#if CB_LOCAL_INPUT
    boardButtonBegin();
#endif
}

void buttonUpdate(uint32_t now)
{
#if CB_LOCAL_INPUT
    // The button has no function once SETUP is entered.
    if (bridgeMode() == BridgeMode::Setup || (int32_t)(now - gNextSample) < 0)
    {
        return;
    }
    gNextSample = now + SetupButton::kSampleMs;
    if (gButton.update(boardButtonAsserted(), now))
    {
        // A press after the window closes is SetupEntry's SETUP:LATE.
        requestSetupEntry(SetupAuthority::LocalButton, now);
    }
#else
    // No local input: the build compiles and is unsupported.
    (void)now;
#endif
}
