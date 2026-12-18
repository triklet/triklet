#include "Indicator.h"

int Indicator::update(uint32_t now)
{
    if (!started_)
    {
        phaseStartedAt_ = now;
        started_ = true;
    }

    const Pattern p = patternFor(held_);

    uint32_t period = 0;
    for (uint8_t i = 0; i < p.phases; i++)
    {
        period += p.durationMs[i];
    }

    if (p.phases <= 1 || period == 0)
    {
        return kIndicatorNever;
    }

    uint32_t pos = (uint32_t)(now - phaseStartedAt_) % period;

    phaseStartedAt_ = now - pos;

    uint8_t ph = 0;
    while (pos >= p.durationMs[ph])
    {
        pos -= p.durationMs[ph];
        ph++;
    }

    phase_ = ph;
    return (int)(p.durationMs[ph] - pos);
}
