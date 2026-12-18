#pragma once

#include <stdint.h>

#include "MinInterval.h"

class PushButton
{
public:
    static const uint32_t kDefaultMinIntervalMs = MinInterval::kDefaultMs;
    static const uint32_t kNoSpacing = MinInterval::kNone;

    explicit PushButton(uint32_t minIntervalMs = kDefaultMinIntervalMs)
        : spacing_(minIntervalMs), consecutive_(0), firedThisPress_(false) {}

    void baseline(bool asserted)
    {
        consecutive_ = 0;
        firedThisPress_ = asserted;
    }

    bool update(bool asserted, bool sampleValid, uint32_t now);

private:
    MinInterval spacing_;
    uint8_t consecutive_;
    bool firedThisPress_;
};
