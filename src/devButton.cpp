#include "generated/target.h"
#include "BoardPins.h"
#include "SetupButton.h"
#include "devButton.h"
#include "bridgeState.h"
#include "setupEntryService.h"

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
    if (bridgeMode() == BridgeMode::Setup || (int32_t)(now - gNextSample) < 0)
    {
        return;
    }
    gNextSample = now + SetupButton::kSampleMs;
    if (gButton.update(boardButtonAsserted(), now))
    {
        requestSetupEntry(SetupAuthority::LocalButton, now);
    }
#else
    (void)now;
#endif
}
