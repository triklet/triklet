#include "PushButton.h"

bool PushButton::update(bool asserted, bool sampleValid, uint32_t now)
{
    if (!sampleValid)
    {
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

    firedThisPress_ = true;

    return spacing_.admit(now);
}
