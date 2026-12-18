#pragma once

#include <stdint.h>

struct Range
{
    uint16_t min;
    uint16_t max;
};

class RangeEvaluator
{
public:
    static const uint16_t kDefaultHysteresisUs = 10;

    static const uint16_t kAxisMinUs = 900;
    static const uint16_t kAxisMaxUs = 2100;

    static uint16_t evaluatedAt(uint16_t value)
    {
        if (value < kAxisMinUs)
            return kAxisMinUs;
        if (value > kAxisMaxUs)
            return kAxisMaxUs;
        return value;
    }

    explicit RangeEvaluator(Range range, uint16_t hysteresisUs = kDefaultHysteresisUs)
        : range_(range), hysteresis_(hysteresisUs), active_(false) {}

    static bool widthIsAcceptable(Range r, uint16_t hysteresisUs = kDefaultHysteresisUs)
    {
        return r.max > r.min && (uint32_t)(r.max - r.min) >= 4u * hysteresisUs;
    }

    static bool separationIsAcceptable(Range a, Range b,
                                       uint16_t hysteresisUs = kDefaultHysteresisUs);

    static bool setIsAcceptable(const Range *r, uint8_t n,
                                uint16_t hysteresisUs = kDefaultHysteresisUs);

    static const uint32_t kOpenBelow = 0u;
    static const uint32_t kOpen = 0xFFFFFFFFu;

    struct Thresholds
    {
        uint32_t enterFrom;
        uint32_t enterTo;
        uint32_t leaveUnder;
        uint32_t leaveOver;

        static bool isOpen(uint32_t t) { return t == kOpenBelow || t == kOpen; }
    };

    static Thresholds thresholdsOf(Range r, uint16_t hysteresisUs = kDefaultHysteresisUs);

    Thresholds thresholds() const { return thresholdsOf(range_, hysteresis_); }

    static bool canEnter(Range r, uint16_t hysteresisUs = kDefaultHysteresisUs);
    static bool canLeave(Range r, uint16_t hysteresisUs = kDefaultHysteresisUs);

    void baseline(uint16_t value)
    {
        const uint16_t v = evaluatedAt(value);
        active_ = (v >= range_.min && v <= range_.max);
    }

    bool update(uint16_t value);

    bool active() const { return active_; }
    Range range() const { return range_; }
    uint16_t hysteresis() const { return hysteresis_; }

private:
    Range range_;
    uint16_t hysteresis_;
    bool active_;
};
