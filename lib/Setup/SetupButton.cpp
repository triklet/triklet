#include "SetupButton.h"

bool SetupButton::update(bool asserted, uint32_t now)
{
    if (!asserted)
    {
        // One released sample inside a press is a bounce; two end it.
        if (pressing_ && ++released_ >= kReleaseSamples)
        {
            pressing_ = false;
            fired_ = false;
            released_ = 0;
        }
        return false;
    }

    released_ = 0;
    if (!pressing_)
    {
        pressing_ = true;
        since_ = now;
    }
    if (fired_ || now - since_ < kPressMs)
    {
        return false;
    }
    fired_ = true;
    return true;
}
