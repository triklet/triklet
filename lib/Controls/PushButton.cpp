#include "PushButton.h"

bool PushButton::update(bool asserted, bool sampleValid, uint32_t now)
{
    if (!sampleValid)
    {
        // No information: cannot join a consecutive pair or end the press.
        consecutive_ = 0;
        return false;
    }

    if (!asserted)
    {
        consecutive_ = 0;
        firedThisPress_ = false;
        return false;
    }

    if (consecutive_ < 2)
    {
        consecutive_++;
    }
    if (consecutive_ < 2 || firedThisPress_)
    {
        return false;
    }

    // Consumed whether or not emitted: that is discarding, not deferring.
    firedThisPress_ = true;

    return spacing_.admit(now);
}
