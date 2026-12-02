#include "Indicator.h"

int Indicator::update(uint32_t now)
{
    if (!started_)
    {
        // The anchor can only be taken here: assertState() has no clock.
        phaseStartedAt_ = now;
        started_ = true;
    }

    const Pattern p = patternFor(held_);

    uint32_t period = 0;
    for (uint8_t i = 0; i < p.phases; i++)
    {
        period += p.durationMs[i];
    }

    // A zero period is a bad table edit; freezing is visible, a loop with no
    // exit is not.
    if (p.phases <= 1 || period == 0)
    {
        return kIndicatorNever;
    }

    // Modular, so a wrap or an arbitrarily late call resynchronises in one
    // pass.
    uint32_t pos = (uint32_t)(now - phaseStartedAt_) % period;

    // The cycle start, not `now`, so a late call does not stretch the pattern.
    phaseStartedAt_ = now - pos;

    // Bounded by p.phases, so a zero-length phase is stepped over.
    uint8_t ph = 0;
    while (pos >= p.durationMs[ph])
    {
        pos -= p.durationMs[ph];
        ph++;
    }

    phase_ = ph;
    return (int)(p.durationMs[ph] - pos);
}
