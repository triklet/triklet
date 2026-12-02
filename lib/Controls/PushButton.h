#pragma once

#include <stdint.h>

#include "MinInterval.h"

// A momentary event on the sample a caller's condition becomes true. Needs two
// consecutive valid samples (an invalid one breaks the run); a press inside the
// minimum interval is discarded. Pass kNoSpacing to hold a shared window.

class PushButton
{
public:
    static const uint32_t kDefaultMinIntervalMs = MinInterval::kDefaultMs;
    static const uint32_t kNoSpacing = MinInterval::kNone;

    explicit PushButton(uint32_t minIntervalMs = kDefaultMinIntervalMs)
        : spacing_(minIntervalMs), consecutive_(0), firedThisPress_(false) {}

    // Reconcile without emitting; a condition already true is consumed.
    void baseline(bool asserted)
    {
        consecutive_ = 0;
        firedThisPress_ = asserted;
    }

    // True on the sample that emits an event.
    bool update(bool asserted, bool sampleValid, uint32_t now);

private:
    MinInterval spacing_;
    uint8_t consecutive_;
    bool firedThisPress_;
};
